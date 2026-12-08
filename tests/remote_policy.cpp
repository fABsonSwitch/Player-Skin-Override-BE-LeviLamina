#include "remote_policy.h"
#include <cassert>
int main(){
    for(int mask=0;mask<32;++mask){
        bool known=mask&1,same=mask&2,local=mask&4,uuid=mask&8,valid=mask&16;
        assert(pso::remoteEligible(known,same,local,uuid,valid)==(mask==17));
    }
}
