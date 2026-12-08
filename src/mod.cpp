#include "ll/api/memory/Hook.h"
#include "remote_policy.h"
#include "refresh_policy.h"
#include "mc/world/actor/player/SerializedSkinImpl.h"
#include "mc/client/multiplayer/ClientLevel.h"
#include "mc/world/actor/player/PlayerListEntry.h"
#include "mc/platform/UUID.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <unordered_map>
#include "ll/api/mod/NativeMod.h"
#include "ll/api/mod/RegisterHelper.h"
#include "mc/client/components/ClientSkinSystem.h"
#include "mc/client/game/IClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/actor/player/SerializedSkinRef.h"
#include "mc/deps/core/image/Image.h"
#include "mc/deps/json/Value.h"
#include "mc/resources/MinEngineVersion.h"
#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <cstdint>

namespace pso {
namespace {
using Microsoft::WRL::ComPtr;
using Clock=std::chrono::steady_clock;
std::atomic_bool enabled{false};
std::mutex cacheMutex;
std::filesystem::path skinPath,configPath;
bool configuredEnabled=true,slim=false;
std::mutex refreshMutex;
ClientLevel* previousLevel=nullptr;
struct Seen {Player const* address;std::string revision;};
std::mutex appliedMutex;
std::unordered_map<mce::UUID,Seen> applied;
std::unordered_map<mce::UUID,Seen> seen;
Clock::time_point nextRefresh{};
std::filesystem::file_time_type stamp{};
std::uintmax_t fileSize=0;
Clock::time_point nextCheck{};
std::shared_ptr<const mce::Image> cached;
std::string skinId;
bool attempted=false;
std::atomic_bool loggedApply{false};

struct ComScope {
    HRESULT result=CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~ComScope(){if(SUCCEEDED(result))CoUninitialize();}
    bool ok() const {return SUCCEEDED(result)||result==RPC_E_CHANGED_MODE;}
};
std::shared_ptr<const mce::Image> readPng(std::filesystem::path const& path) {
    ComScope com;
    if(!com.ok())return {};
    ComPtr<IWICImagingFactory> factory;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(factory.GetAddressOf()))))return {};
    ComPtr<IWICBitmapDecoder> decoder;
    if(FAILED(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnLoad,decoder.GetAddressOf())))return {};
    GUID container{};
    if(FAILED(decoder->GetContainerFormat(&container))||!IsEqualGUID(container,GUID_ContainerFormatPng))return {};
    ComPtr<IWICBitmapFrameDecode> frame;
    if(FAILED(decoder->GetFrame(0,frame.GetAddressOf())))return {};
    UINT w=0,h=0;
    if(FAILED(frame->GetSize(&w,&h))||w!=h||(w!=64&&w!=128))return {};
    ComPtr<IWICFormatConverter> conv;
    if(FAILED(factory->CreateFormatConverter(conv.GetAddressOf())))return {};
    if(FAILED(conv->Initialize(frame.Get(),GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0.0,WICBitmapPaletteTypeCustom)))return {};
    auto image=std::make_shared<mce::Image>(w,h,mce::ImageFormat::RGBA8Unorm,mce::ImageUsage::SRGB);
    image->resizeImageBytesToFitImageDescription();
    if(image->mImageBytes.size()!=static_cast<size_t>(w)*h*4)return {};
    if(FAILED(conv->CopyPixels(nullptr,w*4,w*h*4,image->mImageBytes.data())))return {};
    return image;
}
struct Snapshot {std::shared_ptr<const mce::Image> image;std::string id;bool slim=false;};
Snapshot snapshotLocked(){return configuredEnabled&&cached?Snapshot{cached,skinId+(slim?"_slim":"_wide"),slim}:Snapshot{};}
void readConfig(){
    try{std::ifstream f(configPath);if(!f)return;auto j=nlohmann::json::parse(f);bool on=j.value("enabled",true);auto model=j.value("armModel",std::string("classic"));configuredEnabled=on;slim=model=="slim";}catch(...){/* retain last valid settings */}
}
bool isRemote(IClientInstance& client,Player& player){
    auto* local=client.getLocalPlayer();
    if(!local)return false;
    auto const& own=local->getUuid();auto const& other=player.getUuid();
    return remoteEligible(true,static_cast<Player*>(local)==&player,player.isLocalPlayer(),own==other,(own.a||own.b)&&(other.a||other.b));
}
Snapshot getSkin() {
    std::lock_guard lock(cacheMutex);
    auto now=Clock::now();
    if(now<nextCheck)return snapshotLocked();
    nextCheck=now+std::chrono::milliseconds(250);
    readConfig();
    std::error_code ec;
    auto size=std::filesystem::file_size(skinPath,ec);
    if(ec||size==0||size>1024*1024){cached.reset();attempted=false;return {};}
    auto time=std::filesystem::last_write_time(skinPath,ec);
    if(ec){cached.reset();attempted=false;return {};}
    if(!attempted||stamp!=time||fileSize!=size){
        stamp=time;fileSize=size;attempted=true;
        cached=readPng(skinPath);
        if(cached){
            std::uint64_t hash=14695981039346656037ULL;
            for(auto b:cached->mImageBytes.getSpan()){hash^=b;hash*=1099511628211ULL;}
            skinId="PlayerSkinOverride_"+std::to_string(cached->mWidth)+"_"+std::to_string(hash);
        }
    }
    return snapshotLocked();
}
// Never mutate the received skin or animation component. Compatible standard
// geometry and animation metadata are copied into a new client-only skin.
constexpr std::string_view overridePrefix="PlayerSkinOverride_";
bool ours(SerializedSkinRef const& skin){
    return skin.mSkinImpl&&skin.mSkinImpl->mObject.mId.get().starts_with(overridePrefix);
}
std::unique_ptr<SerializedSkinRef> makeOverride(Snapshot const& snap,Player& player,SerializedSkinRef const& original){
    if(!original.mSkinImpl||ours(original))return {};
    auto const& s=original.mSkinImpl->mObject;
    auto const arm=snap.slim?SharedTypes::persona::ArmSizeType::Slim:SharedTypes::persona::ArmSizeType::Wide;
    auto const standard=snap.slim?"geometry.humanoid.customSlim":"geometry.humanoid.custom";
    bool compatible=!s.mIsPersona&&s.mArmSizeType==arm&&s.mDefaultGeometryName.get()==standard;
    auto patch=compatible?s.mResourcePatch.get():std::string(snap.slim?R"({"geometry":{"default":"geometry.humanoid.customSlim"}})":R"({"geometry":{"default":"geometry.humanoid.custom"}})");
    Json::Value geometry=compatible?Json::Value(s.mGeometryData.get()):Json::Value(Json::Value::NullValue);
    auto version=compatible?s.mGeometryDataMinEngineVersion.get():MinEngineVersion::fromString("1.8.0");
    auto const& uuid=player.getUuid();
    // Distinct IDs avoid sharing skin resources with the local player or
    // with a remote player whose original cape/geometry differs.
    auto id=snap.id+"_"+std::to_string(uuid.a)+"_"+std::to_string(uuid.b);
    auto const& cape=s.mCapeImage.get();
    auto dim=static_cast<ushort>(snap.image->mWidth);
    auto replacement=std::make_unique<SerializedSkinRef>(
        id,patch,*snap.image,dim,dim,cape,static_cast<ushort>(cape.mWidth),static_cast<ushort>(cape.mHeight),
        std::move(geometry),version,compatible?s.mAnimationData.get():std::string{},s.mCapeId.get(),
        true,false,false,s.mIsPersonaCapeOnClassicSkin,false,true);
    replacement->setArmSize(arm);
    replacement->setId(id);replacement->setFullId(id);
    return replacement;
}
LL_TYPE_STATIC_HOOK(ApplySkinHook,ll::memory::HookPriority::Normal,ClientSkinSystem,
    &ClientSkinSystem::applySkinToPlayer,void,IClientInstance& client,Player& player,SerializedSkinRef const& originalSkin){
    std::unique_ptr<SerializedSkinRef> replacement;
    Snapshot snap;
    bool remote=false;
    try{
        remote=enabled.load()&&isRemote(client,player);
        if(remote){
            snap=getSkin();
            if(snap.image)replacement=makeOverride(snap,player,originalSkin);
        }
    }catch(...){replacement.reset();}
    if(replacement){
        origin(client,player,*replacement);
        try{
            std::lock_guard lock(appliedMutex);
            applied.insert_or_assign(player.getUuid(),Seen{&player,snap.id});
        }catch(...){}
        if(!loggedApply.exchange(true)){
            if(auto self=ll::mod::NativeMod::current())self->getLogger().info("PlayerSkinOverride: applying local PNG to remote player");
        }
    }else{
        origin(client,player,originalSkin);
        if(remote){
            try{
                // A call containing our own previously-applied data is not
                // proof of a successful vanilla restore.
                if(!ours(originalSkin)){
                    std::lock_guard lock(appliedMutex);
                    applied.erase(player.getUuid());
                }
            }catch(...){}
        }
    }
}
// Scan only on the client tick. Never retain an actor pointer for later
// dereference; identity/address tokens are compared only against live actors.
LL_TYPE_STATIC_HOOK(SkinTickHook,ll::memory::HookPriority::Normal,ClientSkinSystem,
    &ClientSkinSystem::tick,void,IClientInstance& client){
    origin(client);
    if(!enabled.load())return;
    try{
        std::lock_guard lock(refreshMutex);
        auto* level=client.getLevel();
        if(level!=previousLevel){
            seen.clear();previousLevel=level;nextRefresh={};
            // The apply hook may already have handled players in this new world.
            // Compare their live identities on the scan rather than clearing them.
        }
        if(!level||!client.isWorldActive()||!client.getLocalPlayer()){
            seen.clear();previousLevel=nullptr;
            std::lock_guard state(appliedMutex);applied.clear();return;
        }
        auto now=Clock::now();if(now<nextRefresh)return;nextRefresh=now+std::chrono::milliseconds(250);
        auto snapshot=getSkin();
        std::unordered_map<mce::UUID,Seen> current;
        auto const& list=level->getPlayerList();
        level->forEachPlayer(std::function<bool(Player&)>{[&](Player& player){
            if(!isRemote(client,player))return true;
            auto uuid=player.getUuid();
            std::string appliedRevision;
            {
                std::lock_guard state(appliedMutex);
                auto it=applied.find(uuid);
                if(it!=applied.end()&&it->second.address==&player)appliedRevision=it->second.revision;
            }
            current.emplace(uuid,Seen{&player,appliedRevision});
            if(!needsRefresh(appliedRevision,snapshot.id))return true;
            auto entry=list.find(uuid);
            if(entry==list.end()||ours(entry->second.mSkin.get()))return true;
            ClientSkinSystem::applySkinToPlayer(client,player,entry->second.mSkin.get());
            return true;
        }});
        // Drop disconnected players and stale actor addresses.
        {
            std::lock_guard state(appliedMutex);
            for(auto it=applied.begin();it!=applied.end();){
                auto live=current.find(it->first);
                if(live==current.end()||live->second.address!=it->second.address)it=applied.erase(it);
                else ++it;
            }
        }
        seen.swap(current);
    }catch(...){/* native tick already completed */}
}
}
class Mod {
    ll::mod::NativeMod& self=*ll::mod::NativeMod::current();
    bool installed=false,tickInstalled=false;
public:
    static Mod& getInstance(){static Mod instance;return instance;}
    bool load(){
        skinPath=self.getModDir()/"skins"/"playerskin.png";
        configPath=self.getModDir()/"config"/"config.json";
        std::error_code configError;
        std::filesystem::create_directories(configPath.parent_path(),configError);
        if(!configError&&!std::filesystem::exists(configPath,configError)){std::ofstream f(configPath);f << R"({"enabled":true,"armModel":"classic"})";}
        std::error_code ec;
        std::filesystem::create_directories(skinPath.parent_path(),ec);
        if(ec){self.getLogger().warn("PlayerSkinOverride: cannot create skins directory");}
        self.getLogger().info("PlayerSkinOverride: experimental client skin hook; place PNG in skins/playerskin.png");
        return true;
    }
    bool enable(){
        if(installed)return true;
        installed=ApplySkinHook::hook(true)==0;
        tickInstalled=installed&&SkinTickHook::hook(true)==0;
        enabled=installed;
        if(installed&&!tickInstalled){
            self.getLogger().error("PlayerSkinOverride: live refresh hook unavailable; disabling to avoid an override that cannot be restored in real time");
            enabled=false;
            if(ApplySkinHook::unhook(true))installed=false;
            return false;
        }
        if(!installed)self.getLogger().error("PlayerSkinOverride: skin hook could not be installed");
        return installed;
    }
    bool disable(){
        enabled=false;
        if(tickInstalled){if(!SkinTickHook::unhook(true))return false;tickInstalled=false;}
        {std::lock_guard lock(refreshMutex);seen.clear();previousLevel=nullptr;nextRefresh={};std::lock_guard state(appliedMutex);applied.clear();}
        if(installed){if(!ApplySkinHook::unhook(true))return false;installed=false;}
        std::lock_guard lock(cacheMutex);cached.reset();attempted=false;nextCheck={};loggedApply=false;
        return true;
    }
};
}
LL_REGISTER_MOD(pso::Mod,pso::Mod::getInstance());
