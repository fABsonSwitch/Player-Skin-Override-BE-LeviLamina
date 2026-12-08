#include "refresh_policy.h"
#include <cassert>
int main(){
    assert(!pso::needsRefresh("",""));
    assert(pso::needsRefresh("","skin_a"));
    assert(!pso::needsRefresh("skin_a","skin_a"));
    assert(pso::needsRefresh("skin_a","skin_b"));
    assert(pso::needsRefresh("skin_a",""));
    assert(!pso::needsRefresh("skin_b","skin_b"));
}
