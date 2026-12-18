#include <stdio.h>
#include "gem/BoardModel.h"
#include "gem/MatchEngine.h"

int main(void) {
    BoardModel b;
    int r, c, dr, dc;
    MatchResult mr;
    board_init(&b, 20261216u);
    for (r = 0; r < 8; r++) {
        for (c = 0; c < 8; c++) printf("%d ", (int)b.grid[r][c].color);
        printf("\n");
    }
    printf("valid moves:\n");
    for (r = 0; r < 8; r++) for (c = 0; c < 8; c++) {
        int dirs[2][2] = {{0,1},{1,0}};
        int d;
        for (d = 0; d < 2; d++) {
            int nr = r + dirs[d][0], nc = c + dirs[d][1];
            if (nr >= 8 || nc >= 8) continue;
            BoardModel t = b;
            Pos a = {r,c}, bb = {nr,nc};
            board_swap(&t, a, bb);
            match_find(&t, &mr);
            if (mr.groupCount > 0) {
                CascadeResult cr;
                BoardModel t2 = b;
                board_swap(&t2, a, bb);
                match_resolve_cascade(&t2, &cr);
                printf("(%d,%d)-(%d,%d) steps=%d score=%d groups=%d\n", r,c,nr,nc, cr.stepCount, cr.totalScore, mr.groupCount);
            }
        }
    }
    printf("invalid adjacent:\n");
    for (r = 0; r < 8 && r < 2; r++) for (c = 0; c < 8 && c < 3; c++) {
        int nr = r, nc = c + 1;
        if (nc >= 8) continue;
        BoardModel t = b; Pos a={r,c}, bb={nr,nc};
        board_swap(&t, a, bb); match_find(&t, &mr);
        if (mr.groupCount == 0) printf("(%d,%d)-(%d,%d) invalid, colors %d/%d\n", r,c,nr,nc, b.grid[r][c].color, b.grid[nr][nc].color);
    }
    (void)dr; (void)dc;
    return 0;
}
