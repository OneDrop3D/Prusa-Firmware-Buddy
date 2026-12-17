// OneDrop3D : recopié tel quel dans PrintPreview::stateFromPrinterCheck() (marlin_print_preview.cpp), avant le rapport
// de compatibilité, par son #include, à la même place.
#if HAS_MMU2()
    od3d::spool_assign::apply(); // la bobine de chaque outil du fichier (matière, couleur, reste) et les relais
#endif
