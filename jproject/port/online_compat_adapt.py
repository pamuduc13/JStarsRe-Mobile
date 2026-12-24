"""Exact-anchor room admission checks, leaving native gameplay packets untouched."""
def adapt_compatibility(text, header):
    text='#include "'+header+'"\n#include "imgui/shadnet_notifications_layer.h"\n'+text
    anchor='if (JStarsOnline::friendly_formats && !pr.a_variant) {'
    assert text.count(anchor)==2
    text=text.replace(anchor,'if (JStarsOnline::friendly_formats && !pr.a_variant && !JStarsOnlineCompat::enabled) {')
    for event in ['CREATE_JOIN_ROOM','CREATE_JOIN_ROOM_A']:
        anchor='    return MmSubmitRequest(ctx_id, req_id, ORBIS_NP_MATCHING2_REQUEST_EVENT_'+event+','
        assert text.count(anchor)==1
        code='''    if (JStarsOnlineCompat::enabled) {
        auto selected=JStarsOnlineCompat::SelectFormat(JStarsOnlineCompat::profile,JStarsOnline::RequestedFormat());
        const auto marker=selected.Encode();
        const bool custom_teams=JStarsOnline::friendly_formats &&
            JStarsOnline::RequestedFormat()==JStarsOnline::FriendlyFormat::Teams && CUSTOM_TEAMS_CHANNEL;
        if(selected.duel || custom_teams) {
            req.set_max_slots(2);
            if(req.group_configs_size()>2)return ORBIS_NP_MATCHING2_ERROR_INVALID_ARGUMENT;
            for(auto& group:*req.mutable_group_configs())group.set_slot_count(req.group_configs_size()==1?2:1);
            if(req.has_passwd_slot_mask())req.set_passwd_slot_mask(req.passwd_slot_mask()&3u);
        }
        if(JStarsOnline::friendly_formats && JStarsOnline::RequestedFormat()!=JStarsOnline::FriendlyFormat::Default)for(auto& attr:*req.mutable_external_search_int_attrs()) {
            if(attr.attr_id()==ORBIS_NP_MATCHING2_ROOM_SEARCHABLE_INT_ATTR_EXTERNAL_4_ID)
                attr.set_attr_value(selected.duel?1:0);
        }
        bool found=false;
        for(auto& attr:*req.mutable_internal_bin_attrs()) {
            if(attr.attr_id()!=JStarsOnlineCompat::Attribute)continue;
            // Never overwrite an unknown native/private room attribute.
            const auto& data=attr.data();
            if(found || !selected.duel || data.size()!=JStarsOnline::FriendlyDuelMarker.size() ||
               std::memcmp(data.data(),JStarsOnline::FriendlyDuelMarker.data(),data.size())!=0)
                return ORBIS_NP_MATCHING2_ERROR_INVALID_ARGUMENT;
            attr.set_data(marker.data(),marker.size());found=true;
        }
        if(!found) {
            auto* attr=req.add_internal_bin_attrs();attr->set_attr_id(JStarsOnlineCompat::Attribute);
            attr->set_data(marker.data(),marker.size());
        }
        req.set_internal_bin_attr_count(req.internal_bin_attrs_size());
    }
'''.replace('CUSTOM_TEAMS_CHANNEL','true' if event=='CREATE_JOIN_ROOM' else 'false')
        text=text.replace(anchor,code+anchor)
    anchor='''                if (error_code == 0) request_data = pr.a_variant
                                   ? BuildCreateJoinRoomPayloadA(*ctx, payload, reply.details())
                                   : BuildCreateJoinRoomPayload(*ctx, payload, reply.details());'''
    assert text.count(anchor)==2
    code='''                if(JStarsOnlineCompat::enabled) {
                    unsigned count=0;std::span<const uint8_t> value;
                    for(const auto& attr:reply.details().room_data().bin_attrs_internal()) {
                        if(attr.attr_id()!=JStarsOnlineCompat::Attribute)continue;
                        ++count;value=std::span(reinterpret_cast<const uint8_t*>(attr.data().data()),attr.data().size());
                    }
                    const bool creating=pr.req_event==ORBIS_NP_MATCHING2_REQUEST_EVENT_CREATE_JOIN_ROOM ||
                        pr.req_event==ORBIS_NP_MATCHING2_REQUEST_EVENT_CREATE_JOIN_ROOM_A;
                    const bool matches=JStarsOnlineCompat::Accept(count,value,creating,JStarsOnline::local_duel.load(),JStarsOnline::RequestedFormat()==JStarsOnline::FriendlyFormat::Default);
                    std::fprintf(stderr,"JSTARS_ONLINE_COMPAT event=%u markers=%u matches=%d legacy=%d\\n",
                        unsigned(pr.req_event),count,matches,count==0&&matches);
                    if(matches) {
                        JStarsOnline::ConfirmLobbyIdentity(reply.details().room_data().room_id());
                        JStarsOnline::duel_room_confirmed.store(JStarsOnline::local_duel.load());
                        JStarsOnline::native_room_confirmed.store(JStarsOnline::RequestedFormat()==JStarsOnline::FriendlyFormat::Default);
                    }
                    else {
                        std::shared_ptr<ShadNet::ShadNetClient> client;
                        {std::lock_guard lock(g_mm.mutex);client=g_mm.client;}
                        const auto room_id=reply.details().room_data().room_id();
                        if(client && client->IsAuthenticated() && room_id) {
                            shadnet::LeaveRoomRequest leave;leave.set_room_id(room_id);leave.set_req_id(pr.req_id);
                            client->SubmitRequest(ShadNet::CommandType::LeaveRoom,MakeProtoPayload(leave));
                        }
                        JStarsOnline::duel_room_confirmed.store(false);
                        JStarsOnline::native_room_confirmed.store(true);
                        ImGui::ShadNetNotify::Push(ImGui::ShadNetNotify::Kind::Info,
                            "Online compatibility mismatch. Use the same build, game data, ruleset and FPS on every PC.");
                        error_code=ORBIS_NP_MATCHING2_ERROR_ROOM_NOT_FOUND;
                    }
                }
'''
    text=text.replace(anchor,code+anchor)
    anchor='''    PendingEvent ev{};
    ev.type = PendingEvent::REQUEST_CB;'''
    assert text.count(anchor)==1
    text=text.replace(anchor,'''    if(JStarsOnlineCompat::enabled && error_code==0 && !request_data &&
       (pr.req_event==ORBIS_NP_MATCHING2_REQUEST_EVENT_CREATE_JOIN_ROOM ||
        pr.req_event==ORBIS_NP_MATCHING2_REQUEST_EVENT_CREATE_JOIN_ROOM_A ||
        pr.req_event==ORBIS_NP_MATCHING2_REQUEST_EVENT_JOIN_ROOM ||
        pr.req_event==ORBIS_NP_MATCHING2_REQUEST_EVENT_JOIN_ROOM_A))
        error_code=ORBIS_NP_MATCHING2_ERROR_ROOM_NOT_FOUND;
'''+anchor)
    return text
