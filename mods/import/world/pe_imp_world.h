#ifndef PE_IMP_WORLD_H
#define PE_IMP_WORLD_H
/* The asset types only playing an imported game uses: room logic, door scenes, item tables,
 * pictures and movies (pe_imp_world_types.c). Their store loaders are registered with the store
 * here; a source game's world readers call this from their init, before a scan can emit one, and
 * the catalog lookups for these types call it themselves. Run it once on the main thread before
 * import jobs start; later calls only read. 0, or -1 if the store refused one. */
int pe_imp_world_types_register(void);

#endif
