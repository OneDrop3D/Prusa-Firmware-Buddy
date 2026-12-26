/// @file
/// Le firmware ne se termine jamais : le destructeur d'un objet global ou « static » ne sert pas. Le compilateur l'inscrit
/// pourtant au démarrage (94 fois), ce qui le garde en flash. Avec cette fonction vide, la LTO retire les deux.

extern "C" int __aeabi_atexit(void *, void (*)(void *), void *) {
    return 0;
}
