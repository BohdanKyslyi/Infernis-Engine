////////////////////////////////////////////////////////////////////////////
//	Module 		: sound_collection_storage.cpp
//	Created 	: 13.10.2005
//  Modified 	: 13.10.2005
//	Author		: Dmitriy Iassenev
//	Description : sound collection storage
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "sound_collection_storage.h"
#include "object_broker.h"

CSoundCollectionStorage* g_sound_collection_storage = 0;

class collection_predicate {
private:
    typedef CSoundCollectionStorage::CSoundCollectionParams CSoundCollectionParams;
    typedef CSoundCollectionStorage::SOUND_COLLECTION_PAIR SOUND_COLLECTION_PAIR;

private:
    const CSoundCollectionParams* m_params;

public:
    IC collection_predicate(const CSoundCollectionParams& params) { m_params = &params; }

    IC bool operator()(const SOUND_COLLECTION_PAIR& pair) const {
        return (*m_params == pair.first);
    }
};

CSoundCollectionStorage::~CSoundCollectionStorage() { delete_data(m_objects); }

// Written by Ivan Danko, 2026-12-12: ruler S1 ( script_binder.cpp ) - the search ( what 1 ) and a new collection
// ( what 2 ) timed while a measured net_spawn runs, with the storage size; no timing at other times
// Написано (Ivan Danko, 2026-12-12): замір S1 ( script_binder.cpp ) - пошук ( what 1 ) і нова колекція ( what 2 )
// вимірюються, поки йде виміряний net_spawn, разом із розміром сховища; в інший час без заміру
u64 slr_cpp_now();
void slr_cpp_add(u32 what, u64 start);
void slr_cpp_storage(u32 size);

const CSoundCollectionStorage::SOUND_COLLECTION_PAIR&
CSoundCollectionStorage::object(const CSoundCollectionParams& params) {
    const u64 slr_search = slr_cpp_now();
    slr_cpp_storage(u32(m_objects.size()));
    OBJECTS::const_iterator I =
        std::find_if(m_objects.begin(), m_objects.end(), collection_predicate(params));
    slr_cpp_add(1, slr_search);
    if (I != m_objects.end())
        return (*I);

    const u64 slr_new = slr_cpp_now();
    m_objects.push_back(std::make_pair(params, xr_new<CSoundCollection>(params)));
    slr_cpp_add(2, slr_new);
    return (m_objects.back());
}
