// OneDrop3D : recopié tel quel dans display_ex.cpp, dans l'espace de noms display, avant resource_fd, par son
// #include, à la même place (socle-5, T133 : déplacement pur, sans changement de code).
#if HAS_ILI9488_DISPLAY()
/// OneDrop3D (09/12) : temps passé à chercher et lire les icônes dans qoi.data, et nombre de lectures (OD3D_UI.CSV :
/// res_us, res_reads), pour expliquer les 0,45 s des pages sans illustration
struct ResourceTime {
    const uint32_t start = od3d::perf::cycles();
    explicit ResourceTime(uint32_t reads) { od3d::perf::counters.res_reads += reads; }
    ~ResourceTime() { od3d::perf::counters.res_cycles += od3d::perf::cycles() - start; }
};
#else
struct ResourceTime {
    explicit ResourceTime(uint32_t) {}
};
#endif

