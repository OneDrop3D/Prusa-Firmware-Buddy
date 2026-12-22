#pragma once
// Tâche de fond simulée : le travail se fait tout de suite, sur une horloge à part ; il compte pour actif jusqu'à sa fin (banc_apres.cpp)
#include <cstddef>
#include <functional>
class AsyncJobExecutionControl {
public:
    bool is_discarded() { return false; }
};
class AsyncJob {
public:
    bool is_active() const;
    void issue(const std::function<void(AsyncJobExecutionControl &)> &f);
};
template <class T>
class AsyncJobWithResult;
