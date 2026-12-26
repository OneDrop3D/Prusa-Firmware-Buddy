//
// Created by machaviprace on 22.07.21.
//

#include "gettext_string_hash.hpp"
#include "texts_od3d.hpp"
#include <string.h>
#ifdef OD3D_TEXTS_IN_FILES
    #include <resources/bootstrap.hpp>
#endif

uint32_t gettext_hash_table::hash_string(const char *key) {
    static constexpr uint32_t HASHWORDBITS = 32U;

    uint32_t hval, g;
    const char *str = key;

    /* Compute the hash value for the given string.  */
    hval = 0;
    while (*str != '\0') {
        hval <<= 4U;
        hval += (uint8_t)*str++;
        g = hval & ((uint32_t)0xf << (HASHWORDBITS - 4));
        if (g != 0) {
            hval ^= g >> (HASHWORDBITS - 8);
            hval ^= g;
        }
    }
    return hval;
}

/// This should be explained:
/// Each string has an associate hashing value V, computed by a fixed function.
/// To locate the string we use open addressing with double hashing.
/// The first index will be V % M, where M is the size of the hashing table.
/// If no entry is found, iterating with a second,
/// independent hashing function takes place.
/// This second value will be 1 + V % (M - 2).
///
/// The approximate number of probes will be:
/// - for unsuccessful search:  (1 - N / M) ^ -1
/// - for successful search:    - (N / M) ^ -1 * ln (1 - N / M)
/// where N is the number of keys.
///
/// If we now choose M to be the next prime bigger than 4 / 3 * N, we get the values 4 and 1.85 resp.
/// Because unsuccessful searches are unlikely this is a good value.
/// Formulas: [Knuth, The Art of Computer Programming, Volume 3, Sorting and Searching, 1973, Addison Wesley]
int32_t gettext_hash_table::getIndexOfKey(const char *key) const {

    uint32_t hashVal = hash_string(key);
    uint32_t posInHash = hashVal % hashTable.m_HashSize;
    uint32_t incr = 1 + (hashVal % (hashTable.m_HashSize - 2));
    uint32_t index = 0;

    // get index from hash table
    for (index = getIndexOnPos(posInHash); index > 0; index = getIndexOnPos(posInHash)) {

        index--;

        if (index > hashTable.m_NumOfString) {
            index -= hashTable.m_NumOfString;
        }

        // check string if it matches or error with file occurred return comparison result
        if (checkString(index, key) != 0) {
            return index;
        }

        // if not rehash the string and check it again
        if (posInHash >= hashTable.m_HashSize - incr) {
            posInHash -= hashTable.m_HashSize - incr;
        } else {
            posInHash += incr;
        }
    }
    // return 0, only if no matching string is found
    return index;
}

int32_t gettext_hash_table::getIndexOnPos(uint32_t pos) const {

    if (pos > hashTable.m_HashSize) {
        return 0;
    }
    // move to position in hash table
    if (fseek(m_File, hashTable.m_HashOffset + 4 * pos, SEEK_SET) != 0) {
        return -1;
    }

    // read index in position
    uint32_t indexOfString = 0;
    if (fread(&indexOfString, 4, 1, m_File) != 1) {
        return -1;
    }

    return indexOfString;
}
int8_t gettext_hash_table::checkString(uint32_t index, const char *key) const {

    uint32_t strLen = 0;
    int32_t pos = 0;
    // move to position of length a nd offset of the string to check
    if (fseek(m_File, hashTable.m_OrigOffset + (index * 8), SEEK_SET) != 0) {
        return -1;
    }
    // compute len of key
    uint32_t keyLen = strlen(key);

    // read len and pos of next string
    if (fread(&strLen, 4, 1, m_File) != 1 || fread(&pos, 4, 1, m_File) != 1) {
        return -1;
    }

    // check if the lengths are equal
    if (strLen == 0 || strLen < keyLen) {
        return 0;
    }

    // move to position of string to check
    if (fseek(m_File, pos, SEEK_SET) != 0) {
        return -1;
    }

    // check if the string matches
    //@@TODO: add build procedure to check minimal number of chars to check if the strings are the same
    for (uint32_t i = 0; i < strLen; ++i) {
        char c;
        if (fread(&c, 1, 1, m_File) != 1) {
            return -1;
        }
        if (c != key[i]) {
            return 0;
        }
    }
    return 1;
}
bool gettext_hash_table::Init(FILE *file) {

    static constexpr uint32_t magicHeader = 0x950412de;

    struct Header {
        uint32_t magicNumber = 0;
        uint32_t revision = 1;
    };
    static_assert(sizeof(Header) == 8, "Header size doesn't match its binary representation in an MO file");

    Header header;
    m_File = file;

    // check validity of MO file

    // read the header
    if (fread(&header, sizeof(header), 1, m_File) != 1) {
        return false;
    }

    // check magick number
    if (header.magicNumber != magicHeader) {
        return false;
    }

    // check revision
    if (header.revision != 0) {
        return false;
    }

    if (fread(&hashTable, sizeof(hashTable), 1, m_File) != 1) {
        return false;
    }

    // OneDrop3D: "OD3U", the fast table and the places close the file
    struct {
        char mark[4];
        FastTable table;
        Places places;
    } end;
    const bool ours = fseek(m_File, -long(sizeof(end)), SEEK_END) == 0 && fread(&end, sizeof(end), 1, m_File) == 1 && memcmp(end.mark, "OD3U", 4) == 0;
    fastTable = ours ? end.table : FastTable {};
    places = ours ? end.places : Places {};
#ifdef OD3D_TEXTS_IN_FILES
    // After an update, the error screen comes before the new files: the places of the old ones are other texts
    if (!buddy::resources::has_resources(buddy::resources::revision::standard)) {
        places.scale = 0;
    }
#endif
    return true;
}

int32_t gettext_hash_table::getFastOffset(const char *key) const {
    uint32_t hash = 0x811C9DC5; // FNV-1a; the keys of the file were checked to have distinct hashes
    for (const char *c = key; *c; ++c) {
        hash = (hash ^ uint8_t(*c)) * 0x01000193;
    }
    uint32_t place = hash % fastTable.size;
    for (uint32_t tries = 0; tries < fastTable.size; ++tries, place = (place + 1) % fastTable.size) {
        struct {
            uint32_t hash, offset;
        } slot;
        if (((tries == 0 || place == 0) && fseek(m_File, fastTable.offset + place * sizeof(slot), SEEK_SET) != 0) || fread(&slot, sizeof(slot), 1, m_File) != 1) {
            return FileErrorOccurred;
        }
        if (slot.offset == 0) {
            break;
        }
        if (slot.hash == hash) {
            return slot.offset;
        }
    }
    return TranslationNotFound;
}

int32_t gettext_hash_table::getPlace(const char *key) const {
    const uint32_t offset = places.offset + (uintptr_t(key) - od3d::texts::first) * places.scale / 2;
    if (places.scale <= 2) { // 2: every text fits in its place, nothing to read (English)
        return places.scale ? offset : TranslationNotFound;
    }
    if (od3d::texts::is_kept(m_File, offset)) {
        return offset;
    }
    const od3d::texts::FileLock lock(m_File);
    uint32_t start = 0;
    if (fseek(m_File, offset, SEEK_SET) != 0 || fread(&start, sizeof(start), 1, m_File) != 1) {
        return FileErrorOccurred;
    }
    return uint8_t(start) == 1 ? start >> 8 : offset; // 1: the translation is too long for its place, here is where it is
}

int32_t gettext_hash_table::GetOffset(const char *key) const {
    if (od3d::texts::in_files(key)) {
        return getPlace(key);
    }
    if (fastTable.size == 1) { // OneDrop3D: English translates nothing
        return TranslationNotFound;
    }
    if (fastTable.size) {
        return getFastOffset(key);
    }

    int32_t index = getIndexOfKey(key);
    if (index <= 0) {
        return TranslationNotFound;
    }

    // seek to position of the translated string
    if (fseek(m_File, hashTable.m_TransOffset + (8 * index) + 4, SEEK_SET) != 0) {
        return FileErrorOccurred;
    }

    int32_t posOfTrans = 0;
    if (fread(&posOfTrans, 4, 1, m_File) != 1) {
        return FileErrorOccurred;
    }
    if (fseek(m_File, posOfTrans, SEEK_SET) != 0) {
        return FileErrorOccurred;
    }
    return posOfTrans;
}
