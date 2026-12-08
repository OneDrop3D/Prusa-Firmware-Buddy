#pragma once
// OneDrop3D : nos réglages (od3d_store()) viennent du même faux config_store dans ce test
#include <config_store/store_instance.hpp>

inline ConfigStoreStub &od3d_store() {
    return config_store();
}
