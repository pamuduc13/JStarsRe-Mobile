"""Balance native Matching2 runtime references across online re-entry.

The pinned core owns one reference per created context, not per library init.
A mutex-protected per-context ledger handles repeated deferred destroys and
termination. Signaling thread joins happen outside the ledger lock.
"""


def replace_once(text, old, new):
    assert text.count(old) == 1, ('Matching2 lifecycle anchor', old)
    return text.replace(old, new)


def adapt_room_closure(text):
    text = replace_once(text, '''        case ORBIS_NP_MATCHING2_ROOM_EVENT_KICKEDOUT: {
            p.room_update''', '''        case ORBIS_NP_MATCHING2_ROOM_EVENT_ROOM_DESTROYED:
            if (ctx->room_id != room_id || !cache->rooms.contains(room_id)) {
                return;
            }
            [[fallthrough]];
        case ORBIS_NP_MATCHING2_ROOM_EVENT_KICKEDOUT: {
            p.room_update''')
    return replace_once(text, '''    LOG_DEBUG(Lib_NpMatching2, "RoomEvent ctx={} room={} event={:#x} cause={}",''',
        '''    if (event == ORBIS_NP_MATCHING2_ROOM_EVENT_ROOM_DESTROYED) {
        SignalingHandler::StopMatching2(*ctx, room_id,
            ORBIS_NP_MATCHING2_SIGNALING_ERROR_TERMINATED_BY_MYSELF);
        auto cache = NpHandler::GetInstance().LockMatching2Cache(ctx->ctx_id);
        if (ctx->room_id != room_id || cache->rooms.erase(room_id) == 0) {
            return;
        }
        cache->peers.clear();
        ctx->room_id = 0;
        ctx->my_member_id = 0;
        ctx->is_room_owner = false;
        JStarsOnline::duel_room_confirmed.store(false);
        JStarsOnline::native_room_confirmed.store(true);
        JStarsOnline::ResetLobbyIdentity();
    }

    LOG_DEBUG(Lib_NpMatching2, "RoomEvent ctx={} room={} event={:#x} cause={}",''')


def adapt_matching_api(text):
    text = '#include <array>\n#include <mutex>\n'+text
    text = replace_once(text, 'namespace Libraries::Np::NpMatching2 {', '''namespace Libraries::Np::NpMatching2 {

namespace JStarsMatchingContextRefs {
using Owners = std::array<std::shared_ptr<ContextObject>, ContextManager::kMaxContexts + 1>;
static std::mutex mutex;
static Owners owners{};
static void Acquire(OrbisNpMatching2ContextId id) {
    auto context = NpHandler::GetInstance().GetMatching2ContextManager().Get(id);
    if (!context || id > ContextManager::kMaxContexts) return;
    std::shared_ptr<ContextObject> displaced;
    {
        std::lock_guard lock(mutex);
        if (!IsInitialized()) return;
        if (owners[id] == context) return;
        SignalingHandler::AddContextRef();
        displaced.swap(owners[id]);
        owners[id] = std::move(context);
    }
    if (displaced) SignalingHandler::ReleaseContextRef();
}
static void Release(OrbisNpMatching2ContextId id, const std::shared_ptr<ContextObject>& expected) {
    std::shared_ptr<ContextObject> owned;
    {
        std::lock_guard lock(mutex);
        if (id > ContextManager::kMaxContexts || !expected || owners[id] != expected) return;
        owned.swap(owners[id]);
    }
    if (owned) SignalingHandler::ReleaseContextRef();
}
static Owners TakeAll() {
    Owners result{};
    {
        std::lock_guard lock(mutex);
        result.swap(owners);
    }
    return result;
}
} // namespace JStarsMatchingContextRefs
''')
    assert text.count('        SignalingHandler::AddContextRef();\n    }\n    return rc;') == 2
    text = text.replace('        SignalingHandler::AddContextRef();\n    }\n    return rc;',
                        '        JStarsMatchingContextRefs::Acquire(*ctxId);\n    }\n    return rc;')
    text = replace_once(text, 'if (ctx && ctx->signaling_callback) {\n        SignalingHandler::StopMatching2(*ctx,',
                        'if (ctx) {\n        SignalingHandler::StopMatching2(*ctx,')
    text = replace_once(text, '''    TermEventDispatcher();
    NpHandler::GetInstance().GetMatching2ContextManager().Reset();''', '''    // Every successful context create owns one signaling-runtime reference.
    // Terminate owns no extra reference and must not consume a Sig1 reference.
    auto jstars_owned_contexts = JStarsMatchingContextRefs::TakeAll();
    for (u32 id = 1; id <= ContextManager::kMaxContexts; ++id) {
        auto ctx = NpHandler::GetInstance().GetMatching2ContextManager().Get(
            static_cast<OrbisNpMatching2ContextId>(id));
        if (!ctx) continue;
        SignalingHandler::StopMatching2(*ctx,
            ORBIS_NP_MATCHING2_SIGNALING_ERROR_TERMINATED_BY_MYSELF);
    }
    TermEventDispatcher();
    NpHandler::GetInstance().GetMatching2ContextManager().Reset();''')
    text = replace_once(text, '''    SignalingHandler::ReleaseContextRef();

    return ORBIS_OK;
}

int PS4_SYSV_ABI sceNpMatching2SetDefaultRequestOptParam''', '''    for (const auto& context : jstars_owned_contexts)
        if (context) SignalingHandler::ReleaseContextRef();

    return ORBIS_OK;
}

int PS4_SYSV_ABI sceNpMatching2SetDefaultRequestOptParam''')
    text = replace_once(text, '''    if (!NpHandler::GetInstance().GetMatching2ContextManager().Destroy(ctxId)) {''', '''    auto jstars_context = NpHandler::GetInstance().GetMatching2ContextManager().Get(ctxId);
    if (!NpHandler::GetInstance().GetMatching2ContextManager().Destroy(ctxId)) {''')
    text = replace_once(text, '''    SignalingHandler::ReleaseContextRef();
    return ORBIS_OK;
}

int PS4_SYSV_ABI sceNpMatching2RegisterLobbyMessageCallback''', '''    JStarsMatchingContextRefs::Release(ctxId, jstars_context);
    return ORBIS_OK;
}

int PS4_SYSV_ABI sceNpMatching2RegisterLobbyMessageCallback''')
    return text
