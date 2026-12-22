struct Entry { float* vertices; uint* indices; };
struct TablePush { Entry* table; uint first; uint count; Entry e[6]; };
[[vk::push_constant]] ConstantBuffer<TablePush> gTable;
[shader("compute")]
[numthreads(1, 1, 1)]
void csTable() { for (uint i = 0; i < gTable.count; ++i) gTable.table[gTable.first + i] = gTable.e[i]; }
