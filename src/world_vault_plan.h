/* Local coordinates shared by the generator, the encounter and its tests.
 * A site's +u axis leads from the entrance to the cache. */
#ifndef WORLD_VAULT_PLAN_H
#define WORLD_VAULT_PLAN_H
#include <stdint.h>
enum VaultKind { VkDirt, VkStatue, VkBrazier, VkLibrary, VkWards, VkDecoy, VkCount };
enum VaultTrap { VtCube, VtBones, VtStone, VtPool, VtCount };
enum { VaultRadius=8, VaultHP=200 };
struct VaultPlan {
    int kind,turn,shift,reach,wide,water,guard,trap,second,seal,books,arm[2],side,gem,shelf_u,shelf_v;
};
static inline struct VaultPlan vault_plan(uint32_t code)
{
    struct VaultPlan p;
    p.kind=code%VkCount;
    p.turn=(code>>4)&3;
    p.shift=(int)((code>>6)%3)-1;
    p.reach=1+((code>>8)&1);
    p.wide=p.kind==VkLibrary ? 2 : 0;
    if (p.kind==VkLibrary) p.shift=0;
    p.trap=(code>>9)%VtCount;
    p.water=((code>>11)%4==0);
    p.guard=(code>>13)%5;
    p.second=p.kind==VkDecoy && ((code>>16)&1);
    p.seal=p.kind==VkDecoy && ((code>>17)&1);
    p.books=2+((code>>18)%3);
    p.side=((code>>20)&1) ? -1 : 1;
    p.arm[0]=-(int)((code>>21)%5);
    p.arm[1]=-(int)((code>>24)%5);
    p.gem=(code>>27)&1;
    /* All nine stock shelf columns in the centre of a 5x5 Library. */
    p.shelf_u=(int)((code>>10)%3)-2;
    p.shelf_v=(int)((code>>16)%3)-1;
    return p;
}
static inline int vault_dx(int turn,int u,int v)
{
    return turn==0 ? u : turn==1 ? -v : turn==2 ? -u : v;
}
static inline int vault_dy(int turn,int u,int v)
{
    return vault_dx((turn+3)&3,u,v);
}
#endif
