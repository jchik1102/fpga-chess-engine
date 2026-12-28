// Checks the exchange evaluation against a full search of the recaptures.
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "../engine/model.c"
void *plat_hash; u64 plat_hash_bytes; u64 low_extra_unused;
u64 plat_ms(void){return 0;} int plat_getc(int w){(void)w;return -2;} void plat_write(const char*s){(void)s;} void *plat_resize_hash(u64 b){(void)b;return 0;}
static const int P[7]={0,100,300,300,500,900,10000};
static int value(u8*b,int to,int who){
    int a=least_attacker(b,to,who); if(a<0) return 0;
    int p=b[a],q=b[to]; if((p&7)==KING&&least_attacker(b,to,who^1)>=0) return 0;
    b[to]=p;b[a]=0; int v=P[q&7]-value(b,to,who^1); b[a]=p;b[to]=q; return v>0?v:0;
}
int main(void){ board_init(); srand(3); long n=0,bad=0,lose=0,pawn=0;
 for(int g=0;g<3000;g++){ set_fen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
  for(int ply=0;ply<100;ply++){ move_t l[256]; struct undo u; int k=(int)(generate(l,GEN_ALL)-l),made=0;
   for(int i=0;i<k;i++) if(FLAGS(l[i])==F_CAPTURE){ u8 b[128]; memcpy(b,pos.board,128); int f=FROM(l[i]),t=TO(l[i]),v=P[b[t]&7]; if((b[f]&7)==KING) continue; b[t]=b[f];b[f]=0; v-=value(b,t,pos.side^1);
     int got=capture_loses(l[i]); n++; lose+=got; bad+=got!=(v<0); pawn+=worth[pos.board[f]&7]>worth[pos.board[t]&7]&&pawn_defends(t,pos.side^1)&&!got; }
   for(int t=0;t<20&&k&&!made;t++) made=do_move(l[rand()%k],&u); if(!made)break; } }
 printf("%ld captures, %ld lose, %ld different from the full search; the pawn rule wrongly skips %ld\n",n,lose,bad,pawn); return bad!=0; }
