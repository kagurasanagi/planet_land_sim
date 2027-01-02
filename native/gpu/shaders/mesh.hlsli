// 格子の上の共通の関数。使うシェーダーの側で、この順に配列を宣言してから読む: float3 pos（単位球）、int nb（点ごとに6つ。ないところは -1）
// となりへたどって、一番近い点を探す（planet/mesh.py の nearest_cell）
int nearest_cell(float3 p, int c) {
    float best = dot(p, pos[c]);
    for (int t = 0; t < 4096; t++) {
        int nxt = c;
        for (int k = 0; k < 6; k++) {
            int q = nb[c * 6 + k];
            if (q >= 0) {
                float d = dot(p, pos[q]);
                if (d > best) { best = d; nxt = q; }
            }
        }
        if (nxt == c) break;
        c = nxt;
    }
    return c;
}
