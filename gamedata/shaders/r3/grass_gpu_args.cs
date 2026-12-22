// Written by Ivan Danko, 2026-12-07: the new grass system, pass 3 of 3 - the draw arguments. A thread a list
// ( variant * 64 + grass type, 192 lists ). The blades pass 2 wrote into a list become the instance count of its
// draw ( DrawIndexedInstancedIndirect: the indices of one blade of the grass type, the count, the first index and
// the first vertex of its mesh in the grass vertex and index buffers, hw_Load_Geom ). The count is also added to
// the blades of this kind of pass for "cpu_frame_stats 1" ( read back a few frames later ).
// Створено (Ivan Danko, 2026-12-07): нова система трави, прохід 3 з 3 - аргументи малювання. Потік на список
// ( варіант * 64 + тип трави, 192 списки ). Травинки, які прохід 2 записав у список, стають кількістю екземплярів
// його малювання ( DrawIndexedInstancedIndirect: індекси однієї травинки типу трави, кількість, перший індекс і
// перша вершина її сітки в буферах вершин і індексів трави, hw_Load_Geom ). Кількість також додається до травинок
// цього виду проходу для "cpu_frame_stats 1" ( читається на кілька кадрів пізніше ).
#include "grass_gpu_common.h"

ByteAddressBuffer grass_gpu_objs : register(t2);      // the grass types / типи трави
ByteAddressBuffer grass_gpu_bases : register(t3);     // the first instance of each list / перший екземпляр списку
RWByteAddressBuffer grass_gpu_cursors : register(u3); // the instances taken in each list / зайняті в списку
RWByteAddressBuffer grass_gpu_args : register(u6);    // 20 bytes a list / 20 байтів на список
RWByteAddressBuffer grass_gpu_stats : register(u7);   // the blades by the kind of pass / травинки за видом проходу

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	uint L = id.x;
	if (L >= 192)
		return;
	// a list holds no more than its region ( pass 2 wrote no further ) / список має не більше за свою ділянку
	uint region = grass_gpu_bases.Load(L * 4 + 4) - grass_gpu_bases.Load(L * 4);
	uint cnt = min(grass_gpu_cursors.Load(L * 4), region);
	uint3 mesh = grass_gpu_objs.Load3((L & 63) * 32 + 8); // ( indices, first index, first vertex ) of its grass type
	grass_gpu_args.Store4(L * 20, uint4(mesh.x, cnt, mesh.y, mesh.z));
	grass_gpu_args.Store(L * 20 + 16, 0);
	if (cnt)
		grass_gpu_stats.InterlockedAdd(GG_KIND * 4, cnt);
}
