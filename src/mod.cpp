#include "ll/api/memory/Hook.h"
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
std::filesystem::path skinPath;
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
struct Snapshot {std::shared_ptr<const mce::Image> image;std::string id;};
Snapshot getSkin() {
    std::lock_guard lock(cacheMutex);
    auto now=Clock::now();
    if(now<nextCheck)return {cached,skinId};
    nextCheck=now+std::chrono::seconds(1);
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
    return {cached,skinId};
}
LL_TYPE_STATIC_HOOK(ApplySkinHook,ll::memory::HookPriority::Normal,ClientSkinSystem,
    &ClientSkinSystem::applySkinToPlayer,void,IClientInstance& client,Player& player,SerializedSkinRef const& originalSkin){
    std::unique_ptr<SerializedSkinRef> replacement;
    try {
        auto* local=client.getLocalPlayer();
        if(enabled.load()&&local&&static_cast<Player*>(local)!=&player){
            auto snapshot=getSkin();
            if(snapshot.image){
                auto dim=static_cast<ushort>(snapshot.image->mWidth);
                mce::Image cape;
                ushort zero=0;
                replacement=std::make_unique<SerializedSkinRef>(
                    snapshot.id,R"({"geometry":{"default":"geometry.humanoid.custom"}})",
                    *snapshot.image,dim,dim,cape,zero,zero,
                    Json::Value(Json::Value::NullValue),MinEngineVersion::fromString("1.8.0"),
                    "","",true,false,false,false,false,true);
                replacement->setId(snapshot.id);
                replacement->setFullId(snapshot.id);
            }
        }
    } catch(...) {replacement.reset();}
    if(replacement){
        if(!loggedApply.exchange(true)){
            if(auto self=ll::mod::NativeMod::current())self->getLogger().info("PlayerSkinOverride: applying local PNG to remote player");
        }
        origin(client,player,*replacement);
    }else origin(client,player,originalSkin);
}
}
class Mod {
    ll::mod::NativeMod& self=*ll::mod::NativeMod::current();
    bool installed=false;
public:
    static Mod& getInstance(){static Mod instance;return instance;}
    bool load(){
        skinPath=self.getModDir()/"skins"/"playerskin.png";
        std::error_code ec;
        std::filesystem::create_directories(skinPath.parent_path(),ec);
        if(ec){self.getLogger().warn("PlayerSkinOverride: cannot create skins directory");}
        self.getLogger().info("PlayerSkinOverride: experimental client skin hook; place PNG in skins/playerskin.png");
        return true;
    }
    bool enable(){
        if(installed)return true;
        installed=ApplySkinHook::hook(true)==0;
        enabled=installed;
        if(!installed)self.getLogger().error("PlayerSkinOverride: skin hook could not be installed");
        return installed;
    }
    bool disable(){
        enabled=false;
        if(installed){if(!ApplySkinHook::unhook(true))return false;installed=false;}
        std::lock_guard lock(cacheMutex);cached.reset();attempted=false;nextCheck={};loggedApply=false;
        return true;
    }
};
}
LL_REGISTER_MOD(pso::Mod,pso::Mod::getInstance());
