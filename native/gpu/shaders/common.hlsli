// 計算シェーダーの共通部分。1つの計算は「#ifdef 名前 … #endif」の中に書き、配列は渡す順に BUF(型, 名前, 番号) で受け取る
#define BUF(type, name, slot) RWStructuredBuffer<type> name : register(u##slot)
#define PARAMS(list) cbuffer Params : register(b0) { uint N; list }
#define KERNEL [numthreads(64, 1, 1)] void main(uint3 id : SV_DispatchThreadID)
#define TID(i) int i = (int)id.x; if (id.x >= N) return
