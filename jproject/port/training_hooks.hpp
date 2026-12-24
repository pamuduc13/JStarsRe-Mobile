// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "mods.hpp"

namespace JStarsTraining {
// A pre-entry hook for a specific externally decoded instruction prefix.
// Verified entry points with relative calls use an absolute-call relocation.
// Existing JStarsMods::Transaction owns installation and rollback. Production
// Training sites are deliberately not registered until menu/rules are ready.
class EntryHook {
    void* trampoline_=nullptr;
    size_t length_=0;
    static void AbsoluteJump(unsigned char* p,uintptr_t target) {
        // jmp qword ptr [rip+0]; preserves every register and RFLAGS.
        const unsigned char opcode[]={0xff,0x25,0,0,0,0};
        std::memcpy(p,opcode,6);std::memcpy(p+6,&target,8);
    }
public:
    EntryHook()=default;
    EntryHook(const EntryHook&)=delete;
    EntryHook& operator=(const EntryHook&)=delete;
    ~EntryHook(){if(trampoline_)VirtualFree(trampoline_,0,MEM_RELEASE);}
    // Lifetime: install only while guest execution has not started; keep this
    // object alive until every guest thread has exited and transaction rollback
    // is complete. Callbacks must match the original PS4 SysV ABI exactly.
    JStarsMods::Patch Prepare(uintptr_t base,size_t module_size,size_t rva,
                             const std::vector<unsigned char>& verified_prefix,
                             uintptr_t callback) {
        using JStarsMods::Require;
        Require(!trampoline_ && callback && base,"invalid/repeated hook preparation");
        Require(verified_prefix.size()>=14 && verified_prefix.size()<=64,"invalid hook prefix length");
        const bool battle_phase_call=
            (rva==0x375d0 && verified_prefix==JStarsMods::Hex("554889e5415653e8b4f2fdff85c0")) ||
            (rva==0x376e0 && verified_prefix==JStarsMods::Hex("554889e5415653e8a4f1fdff85c0"));
        const bool channel_call=(rva==0x2b3590 &&
            verified_prefix==JStarsMods::Hex("554889e54157415653504989ffe8ce8a0000")) ||
            (rva==0x1a39c0 && verified_prefix==JStarsMods::Hex("554889e54157415653504989ffe80e8b0000"));
        const bool friendly_input_call=rva==0x1a35a0 &&
            verified_prefix==JStarsMods::Hex("554889e553504889fbe8f2bf1000");
        const bool battle_driver_call=rva==0x912e0 &&
            verified_prefix==JStarsMods::Hex("554889e54157415653504989ffe89e240400");
        const bool battle_phase_four=rva==0x377c0 &&
            verified_prefix==JStarsMods::Hex("554889e541574156415541545350");
        const bool battle_clock_call=rva==0xb1100 &&
            verified_prefix==JStarsMods::Hex("554889e54156534889fbe88157f6ff");
        const bool support_duration_call=rva==0x55c20 &&
            verified_prefix==JStarsMods::Hex("554889e553504889fbe872470300");
        const bool cpu_plan_call=rva==0x3ab0 &&
            verified_prefix==JStarsMods::Hex("554889e553504889fbe892240100");
        const bool bgm_title_call=rva==0x2ef100 &&
            verified_prefix==JStarsMods::Hex("554889e541565389f3e87252f8ff");
        const bool stamina_delta_call=rva==0x5dea0 &&
            verified_prefix==JStarsMods::Hex("554889e54156534189f64889fbe8cee6fdff");
        const bool job_batch_wait=rva==0x34d8e0 &&
            verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec28");
        const bool duel_resource_start=rva==0x1d8b60 &&
            verified_prefix==JStarsMods::Hex("554889e541574156534883ec184c8b3564b26000");
        const bool movie_destructor=
            (rva==0x197360 && verified_prefix==JStarsMods::Hex("554889e553504889fb488d0580f66200")) ||
            (rva==0x1973f0 && verified_prefix==JStarsMods::Hex("554889e553504889fb488d05f0f56200"));
        const bool sound_stream_destructor=rva==0x2edce0 &&
            verified_prefix==JStarsMods::Hex("554889e553504889fb488d0520664e00");
        const bool hud_draw_branch=(rva==0xb8e50 || rva==0xba880 || rva==0xbcdb0 || rva==0xbd2c0 ||
            rva==0xc4a30 || rva==0xca3e0 || rva==0xcc2c0 || rva==0xce640 || rva==0xb7d60 || rva==0xc54c0) &&
            verified_prefix==JStarsMods::Hex("554889e553504889fb837b28027307");
        const bool aspect_widget=
            (rva==0x9a720 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec28")) ||
            (rva==0xbb830 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec38")) ||
            (rva==0xc2a90 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec38")) ||
            (rva==0xc6160 && verified_prefix==JStarsMods::Hex("554889e54156534889fb837b2802")) ||
            (rva==0xcac40 && verified_prefix==JStarsMods::Hex("554889e553504889fb837b5c007406837b280273074883c4085b5dc3")) ||
            ((rva==0xcd760 || rva==0xcec40) && verified_prefix==JStarsMods::Hex("554889e54156534883ec104889fb")) ||
            ((rva==0xcfbe0 || rva==0xc0640) && verified_prefix==JStarsMods::Hex("554889e54156534889fb837b280273055b415e5dc3"));
        const bool clone_marker_destructor=rva==0xbad60 &&
            verified_prefix==JStarsMods::Hex("554889e54156534889fb488d051ff96f00");
        const bool clone_hit_event_branch=rva==0x9700 &&
            verified_prefix==JStarsMods::Hex("488bbf180c000031c04885ff742d");
        const bool cloak_model_release=rva==0x11100 &&
            verified_prefix==JStarsMods::Hex("554889e553504889fb837b08007433");
        // Closed list of prefixes audited by check_training.py. Adding a site
        // requires a new whole-instruction/PC-independence check, not merely
        // passing arbitrary expected bytes from a manifest.
        const bool clone_animation_getter=(rva==0xfcb0 || rva==0xfda0 || rva==0xfe10 || rva==0xfe80) &&
            verified_prefix==JStarsMods::Hex("554889e54156534189f64889fb4181fe6f010000");
        // The whole leaf is copied so all three short branches retain their
        // targets within the trampoline, including both early returns.
        const bool voltage_gain=rva==0x8f2d0 && verified_prefix==JStarsMods::Hex(
            "83bf50010000007429837f080075234863c631c903948740010000780e81fa4c1d0000b94c1d00000f4eca898c8740010000c3");
        const bool custom_bgm=
            bgm_title_call ||
            (rva==0x1cb7f0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534881ec90000000")) ||
            (rva==0x1cfb60 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec284889fb")) ||
            (rva==0x193500 && verified_prefix==JStarsMods::Hex("554889e5415741564154534881ecc0000000")) ||
            (rva==0x1cc5e0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534889fb")) ||
            ((rva==0x1cc1d0 || rva==0x1cc040) && verified_prefix==JStarsMods::Hex("554889e54156534889fb486383d8000000")) ||
            (rva==0x1d04d0 && verified_prefix==JStarsMods::Hex("554889e5415741564155415453504889fb")) ||
            ((rva==0x2eef60 || rva==0x2eede0) && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec18")) ||
            ((rva==0x2eea60 || rva==0x2ee180) && verified_prefix==JStarsMods::Hex("554889e553504889fb488bbb20010000")) ||
            (rva==0x2ef500 && verified_prefix==JStarsMods::Hex("554889e553504889fb488b7b084885ff")) ||
            (rva==0x4ade70 && verified_prefix==JStarsMods::Hex("554889e54156534883ec10c5fa1145ec"));
        const bool control_settings =
            (rva==0x1cd470 && verified_prefix==JStarsMods::Hex("554889e54157415653504189f64989ff")) ||
            (rva==0x1cd5d0 && verified_prefix==JStarsMods::Hex("554889e553504889fb8b83cc000000")) ||
            (rva==0x1d15c0 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec18")) ||
            (rva==0x263be0 && verified_prefix==JStarsMods::Hex("554889e54156534989fe41837e2800")) ||
            (rva==0x1d1c50 && verified_prefix==JStarsMods::Hex("554889e553504889fb89f083fe03")) ||
            (rva==0x1cd210 && verified_prefix==JStarsMods::Hex(
                "4881c7b400000031c931d24889fe669083fa027f1b8b46d0ffc23b06488d7604b80100000074e9eb150f1f800000000048ffc14883c70c31c083f9027ccbc3"));
        bool admitted=custom_bgm || control_settings || sound_stream_destructor || voltage_gain || clone_animation_getter || battle_phase_call || channel_call || friendly_input_call || battle_driver_call || battle_phase_four || battle_clock_call || support_duration_call || cpu_plan_call || stamina_delta_call || job_batch_wait || duel_resource_start || movie_destructor || clone_marker_destructor || hud_draw_branch || aspect_widget || clone_hit_event_branch || cloak_model_release ||
            (rva==0x3e6430 && verified_prefix==JStarsMods::Hex("554889e54157415653504989d74189f6")) ||
            (rva==0x33aac0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534883ec20")) ||
            (rva==0x32b3e0 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec58")) ||
            (rva==0x23b0c0 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec78")) ||
            (rva==0x52c460 && verified_prefix==JStarsMods::Hex("488b4f20488b41504189f04a3914c0")) ||
            (rva==0x63030 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec28")) ||
            (rva==0x8ded0 && verified_prefix==JStarsMods::Hex("554889e54157415653508b5f30448b7734")) ||
            (rva==0x34be0 && verified_prefix==JStarsMods::Hex("554889e54157415653504d89c64989cf")) ||
            (rva==0x76a60 && verified_prefix==JStarsMods::Hex("554889e541574156534883ec584889fb")) ||
            (rva==0x76b20 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ecb8000000")) ||
            (rva==0x93ee0 && verified_prefix==JStarsMods::Hex("554889e54156534989fe4989b6d8000000")) ||
            (rva==0x4e1f0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534881eca0000000")) ||
            (rva==0x2e9200 && verified_prefix==JStarsMods::Hex("554889e541574156534883ec184889fb")) ||
            (rva==0x293e70 && verified_prefix==JStarsMods::Hex("554889e541574156415541545350448945d4")) ||
            (rva==0x1bcf50 && verified_prefix==JStarsMods::Hex("554889e5415741564154534889fb")) ||
            (rva==0x1c5b70 && verified_prefix==JStarsMods::Hex("554889e5415741564154534989fe")) ||
            (rva==0x2b7880 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881e4e0ffffff")) ||
            (rva==0x2e00d0 && verified_prefix==JStarsMods::Hex("554889e553504889fbc7436800000000")) ||
            (rva==0x2e01e0 && verified_prefix==JStarsMods::Hex("554889e5488b4730486357184889f7")) ||
            (rva==0x1ac1a0 && verified_prefix==JStarsMods::Hex("c70700000000c7470400000000c7473002000000")) ||
            (rva==0xde320 && verified_prefix==JStarsMods::Hex("554889e54157415641545389f34989fe")) ||
            (rva==0x1c0790 && verified_prefix==JStarsMods::Hex("554889e54156534889fb488b7b10")) ||
            (rva==0x1a3c10 && verified_prefix==JStarsMods::Hex("554889e553504889fb488bbb90000000")) ||
            (rva==0x2b12d0 && verified_prefix==JStarsMods::Hex("486387400100008974c74048638740010000")) ||
            (rva==0x106310 && verified_prefix==JStarsMods::Hex("554889e54157415653504989fe418b4670")) ||
            (rva==0x1c0e30 && verified_prefix==JStarsMods::Hex("554889e5415741564154534989fc")) ||
            (rva==0x1c1580 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec28")) ||
            (rva==0x1c1920 && verified_prefix==JStarsMods::Hex("554889e5415741564155415453504889fb")) ||
            (rva==0x2b7410 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec18")) ||
            (rva==0x1b36a0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534989fc")) ||
            (rva==0x94100 && verified_prefix==JStarsMods::Hex("89c889d189f2488b7750488b36f60602")) ||
            (rva==0x75880 && verified_prefix==JStarsMods::Hex("554889e541574156415541545350")) ||
            (rva==0x94160 && verified_prefix==JStarsMods::Hex("554889e54156534889fb488b8320010000")) ||
            ((rva==0x93b80 || rva==0x94260) && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec18")) ||
            (rva==0xafef0 && verified_prefix==JStarsMods::Hex("4883c630488b4f500f1f840000000000")) ||
            (rva==0x1d740 && verified_prefix==JStarsMods::Hex("554889e54156534989fe498b9e88000000")) ||
            (rva==0x1d950 && verified_prefix==JStarsMods::Hex("554889e553504889fbbf02000000")) ||
            (rva==0x1da20 && verified_prefix==JStarsMods::Hex("554889e54157415653504889fb488b7b28")) ||
            (rva==0x2e5c0 && verified_prefix==JStarsMods::Hex("c5fa108fd40a0000c5f857c0c5f82ec8")) ||
            (rva==0x106870 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881e4e0ffffff")) ||
            (rva==0x47240 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec58")) ||
            (rva==0x47990 && verified_prefix==JStarsMods::Hex("554889e541574156534881ec88000000")) ||
            (rva==0x4a9c0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534883ec30")) ||
            (rva==0x2872b0 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec48")) ||
            (rva==0x48200 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ec18010000")) ||
            (rva==0x8c640 && verified_prefix==JStarsMods::Hex("554889e5415741564154534189cc4989d6")) ||
            (rva==0x8c5d0 && verified_prefix==JStarsMods::Hex("554889e54157415653504189d74989f6")) ||
            (rva==0x8fae0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534883ec20")) ||
            (rva==0x8b110 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec48")) ||
            (rva==0x8b2e0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534989f7")) ||
            (rva==0xd8650 && verified_prefix==JStarsMods::Hex("554889e5415741564154534889fb")) ||
            (rva==0xc1370 && verified_prefix==JStarsMods::Hex("554889e54156534883ec104889fb")) ||
            (rva==0x10edb0 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec28")) ||
            (rva==0x113ee0 && verified_prefix==JStarsMods::Hex("554889e54156534989f64889fb418b4628")) ||
            (rva==0x1115c0 && verified_prefix==JStarsMods::Hex("554889e54157415653504989f64889fb")) ||
            (rva==0x113290 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec38")) ||
            (rva==0x112510 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec18")) ||
            (rva==0x112af0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534889fb")) ||
            (rva==0x263460 && verified_prefix==JStarsMods::Hex("554889e54156534989f6488b5f38")) ||
            (rva==0x257860 && verified_prefix==JStarsMods::Hex("554889e553504889fbc5fa108358020000")) ||
            (rva==0x2f7c10 && verified_prefix==JStarsMods::Hex("554889e553504889fb8b431083f807")) ||
            (rva==0x197220 && verified_prefix==JStarsMods::Hex("554889e54157415653504889fb31d231c9")) ||
            (rva==0x58220 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec28")) ||
            (rva==0x58850 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec18")) ||
            (rva==0x57870 && verified_prefix==JStarsMods::Hex("554889e541574156415541545350")) ||
            (rva==0x57fe0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534989fe")) ||
            (rva==0x58d50 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ecb8000000")) ||
            (rva==0x59480 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ecf8000000")) ||
            (rva==0x59ff0 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec18")) ||
            (rva==0x57a50 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec48")) ||
            (rva==0x624f0 && verified_prefix==JStarsMods::Hex("554889e54156534889f34989fe498d96c0000000")) ||
            (rva==0x64da0 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ecf8000000")) ||
            (rva==0x26450 && verified_prefix==JStarsMods::Hex("554889e54156534883ec10488b01")) ||
            (rva==0x89ac0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534883ec20")) ||
            (rva==0x29f800 && verified_prefix==JStarsMods::Hex("554889e5415741564154534881ec10010000")) ||
            (rva==0x295110 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ec281c0000")) ||
            (rva==0x210bf0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534883ec104989ff")) ||
            (rva==0x210e20 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec18")) ||
            (rva==0x1dc330 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ec88000000")) ||
            (rva==0x212600 && verified_prefix==JStarsMods::Hex("554889e541574156415541545350")) ||
            (rva==0x217f40 && verified_prefix==JStarsMods::Hex("554889e54156534189f64889fb4489b3b8010000")) ||
            ((rva==0x2180d0 || rva==0x218b80) &&
             verified_prefix==JStarsMods::Hex("554889e54157415653504989fe4183be4001000000")) ||
            (rva==0x2160e0 && verified_prefix==JStarsMods::Hex("554889e553504889fb83bb4001000000")) ||
            (rva==0x217ed0 && verified_prefix==JStarsMods::Hex("554889e54157415653504189f64989ff")) ||
            (rva==0x217e20 && verified_prefix==JStarsMods::Hex("554889e54157415653504189f64989ff")) ||
            ((rva==0x1a4120 || rva==0x1a4620) &&
             verified_prefix==JStarsMods::Hex("554889e5415741564155415453504889fb")) ||
            (rva==0x1d96d0 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881e4e0ffffff")) ||
            (rva==0x17550 && verified_prefix==JStarsMods::Hex("4863c6488d0440488b4a1048894cc740")) ||
            (rva==0x90920 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec58")) ||
            (rva==0x5dfa0 && verified_prefix==JStarsMods::Hex("554889e54156534889fb448b83ac000000")) ||
            (rva==0x37250 && verified_prefix==JStarsMods::Hex("554889e541574156415541545350")) ||
            ((rva==0x26f8d0 || rva==0x26f970 || rva==0x26fb80) &&
             verified_prefix==JStarsMods::Hex("4c8b542410488b442408c7875008000003000000")) ||
            (rva==0x51d30 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec18")) ||
            (rva==0x84e20 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec18")) ||
            (rva==0x85430 && verified_prefix==JStarsMods::Hex("554889e541574156534883ec3889f0")) ||
            ((rva==0x85300 || rva==0x85ac0) && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec38")) ||
            (rva==0x52dce0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534989d74989f4")) ||
            (rva==0x654e0 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ece8010000")) ||
            (rva==0x7e690 && verified_prefix==JStarsMods::Hex("554889e541574156415541545350")) ||
            (rva==0x7e990 && verified_prefix==JStarsMods::Hex("554889e5415741564154534989f6")) ||
            (rva==0x420ae0 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec28")) ||
            (rva==0x65780 && verified_prefix==JStarsMods::Hex("554889e5415741564154534883ec10")) ||
            (rva==0x325ca0 && verified_prefix==JStarsMods::Hex("89f1488b4720486bd168488b0c10")) ||
            (rva==0x247960 && verified_prefix==JStarsMods::Hex("554889e54156534881ec10040000")) ||
            (rva==0x8a9d0 && verified_prefix==JStarsMods::Hex("554889e5415741564155415453504989ff")) ||
            (rva==0x381e0 && verified_prefix==JStarsMods::Hex("554889e54157415653504889f34989ff")) ||
            (rva==0x51c40 && verified_prefix==JStarsMods::Hex("554889e54157415653504989f64989ff")) ||
            (rva==0x3f360 && verified_prefix==JStarsMods::Hex("554889e54156534189f689f931c04585f6")) ||
            (rva==0x769f0 && verified_prefix==JStarsMods::Hex("554889e54156534889fb837b3400")) ||
            (rva==0x69380 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec58")) ||
            (rva==0x69850 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec38")) ||
            (rva==0x4f660 && verified_prefix==JStarsMods::Hex("448b8f183b000041ffc931c04531c0")) ||
            (rva==0x54190 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec58")) ||
            (rva==0x56f30 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec78")) ||
            (rva==0x77590 && verified_prefix==JStarsMods::Hex("554889e5415741565350c5fa1145e4")) ||
            (rva==0x773d0 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ecb8000000")) ||
            (rva==0x76ee0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534881eca0000000")) ||
            (rva==0x77040 && verified_prefix==JStarsMods::Hex("554889e5415741564154534881ecc0000000")) ||
            (rva==0xbae20 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec18")) ||
            (rva==0xbb830 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec38")) ||
            (rva==0x622a0 && verified_prefix==JStarsMods::Hex("b8010000004088f1d3e08b8f80000000")) ||
            (rva==0x50d50 && verified_prefix==JStarsMods::Hex("554889e5415741564154534883ec10")) ||
            (rva==0x5cfc0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534883ec10")) ||
            (rva==0x89a60 && verified_prefix==JStarsMods::Hex("554889e54157415653504889fbf6430801")) ||
            (rva==0x2b790 && verified_prefix==JStarsMods::Hex("554889e54157415653504889fb486383b4000000")) ||
            (rva==0x128560 && verified_prefix==JStarsMods::Hex("895704890f4489470889770c428d4406ff")) ||
            (rva==0x136560 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881e4e0ffffff")) ||
            (rva==0x137f00 && verified_prefix==JStarsMods::Hex("554889e5415741564154534881e4e0ffffff")) ||
            (rva==0xa0a40 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec48")) ||
            (rva==0x13b090 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ecd8010000")) ||
            (rva==0x1fbbc0 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec48")) ||
            (rva==0xb3760 && verified_prefix==JStarsMods::Hex("554889e54157415653504889fb837b2c00")) ||
            (rva==0x5c430 && verified_prefix==JStarsMods::Hex("554889e54156534889fb488b03be04000000")) ||
            (rva==0x5c4f0 && verified_prefix==JStarsMods::Hex("554889e54157415653504889fb488b03")) ||
            (rva==0x55770 && verified_prefix==JStarsMods::Hex("554889e553504889fbbf02000000")) ||
            (rva==0x2602b0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534889fb")) ||
            (rva==0x8ed70 && verified_prefix==JStarsMods::Hex("554889e54156534889fb837b2801")) ||
            (rva==0x8f310 && verified_prefix==JStarsMods::Hex("554889e54157415653504189f64889fb")) ||
            (rva==0x8f8d0 && verified_prefix==JStarsMods::Hex("554889e541574156534883ec284189f6")) ||
            (rva==0x28c10 && verified_prefix==JStarsMods::Hex("554889e54157415641545389f34989fc")) ||
            (rva==0x28b70 && verified_prefix==JStarsMods::Hex("554889e541574156535089f34989ff")) ||
            (rva==0x123d0 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec18")) ||
            (rva==0x5dd10 && verified_prefix==JStarsMods::Hex("554889e54156534889fb488b03be12000000")) ||
            (rva==0xb0ab0 && verified_prefix==JStarsMods::Hex("554889e54156534889fbbe0f000000")) ||
            (rva==0xb0d70 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec28")) ||
            (rva==0xa0830 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec18")) ||
            (rva==0x2f6b60 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec38")) ||
            (rva==0x2f7f70 && verified_prefix==JStarsMods::Hex("554889e54157415653504889fb486383c0030000")) ||
            (rva==0x2f8090 && verified_prefix==JStarsMods::Hex("554889e54156534889fb83bbc003000000")) ||
            (rva==0x2f8120 && verified_prefix==JStarsMods::Hex("486387c0030000486bc0588b440754")) ||
            (rva==0x3436d0 && verified_prefix==JStarsMods::Hex("4863c6488d044048c1e0044863440710")) ||
            (rva==0x2f7d80 && verified_prefix==JStarsMods::Hex("554889e541574156415541545350")) ||
            (rva==0x2b6f0 && verified_prefix==JStarsMods::Hex("554889e54157415653504889fb488dbb50010000")) ||
            (rva==0x2dc20 && verified_prefix==JStarsMods::Hex("554889e541574156534883ec284889fb")) ||
            (rva==0x56e50 && verified_prefix==JStarsMods::Hex("554889e553504889fb83bb5802000000")) ||
            (rva==0x8a0e0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534883ec20")) ||
            (rva==0x89fe0 && verified_prefix==JStarsMods::Hex("554889e541574156534883ec184189f6")) ||
            (rva==0x4ccb0 && verified_prefix==JStarsMods::Hex("554889e54156534989f64889fbc78348060000000080bf")) ||
            (rva==0x4b280 && verified_prefix==JStarsMods::Hex("554889e54156534889f34989fe498d7e10")) ||
            (rva==0x1e6150 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ecb8000000")) ||
            (rva==0x4b2c0 && verified_prefix==JStarsMods::Hex("554889e54156534883ec104189f6")) ||
            (rva==0x4b360 && verified_prefix==JStarsMods::Hex("554889e54157415653504989ffbf01000000")) ||
            (rva==0x32ed0 && verified_prefix==JStarsMods::Hex("554889e5415741564154534881ec80000000")) ||
            (rva==0x2ce80 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ecf8000000")) ||
            (rva==0x2ee10 && verified_prefix==JStarsMods::Hex("554889e54156534883ec104889fb")) ||
            ((rva==0xd95c0 || rva==0xd9600) &&
             verified_prefix==JStarsMods::Hex("554889e54156534989fe4863de498bbcde00010000")) ||
            (rva==0x625e0 && verified_prefix==JStarsMods::Hex("554889e54156534883ec404889fb"));
        admitted = admitted || (rva==0x7f5c0 &&
            verified_prefix==JStarsMods::Hex("554889e541574156534881ec88000000"));
        admitted = admitted ||
            (rva==0x41590 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ecd8080000")) ||
            (rva==0x82aa0 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ec48010000")) ||
            (rva==0x81870 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ece8070000")) ||
            (rva==0x80b80 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ece8000000")) ||
            (rva==0x7ec20 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534881ecc8000000"));
        admitted = admitted || (rva==0x248a70 &&
            verified_prefix==JStarsMods::Hex("554889e54157415653504989fe418b4628"));
        admitted = admitted || (rva==0xbf170 &&
            verified_prefix==JStarsMods::Hex("554889e54156534889fb837b2802"));
        admitted = admitted || (rva==0x112150 &&
            verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec48"));
        admitted = admitted || (rva==0x235070 &&
            verified_prefix==JStarsMods::Hex("554889e541574156415541545350"));
        admitted = admitted || (rva==0x190a00 &&
            verified_prefix==JStarsMods::Hex("554889e5415741564154534989fe"));
        admitted = admitted || (rva==0xbe1d0 &&
            verified_prefix==JStarsMods::Hex("554889e54157415641554154534881e4e0ffffff"));
        admitted = admitted || (rva==0x692a0 &&
            verified_prefix==JStarsMods::Hex("554889e541574156535089f34989ff"));
        admitted = admitted || (rva==0x69db0 &&
            verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec28"));
        admitted = admitted || (rva==0x212d80 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec58")) ||
            (rva==0x213200 && verified_prefix==JStarsMods::Hex("4889f88b481889ca81ca00000080"));
        admitted = admitted || (rva==0x210cf0 && verified_prefix==JStarsMods::Hex("554889e54156534989f64889fb8bb3900a0000"));
        admitted = admitted || (rva==0x214ae0 && verified_prefix==JStarsMods::Hex("554889e5415653c5fa104714c5fa104f24"));
        admitted = admitted ||
            (rva==0x9f60 && verified_prefix==JStarsMods::Hex("554889e54157415641554154534883ec58")) ||
            (rva==0x7e40 && verified_prefix==JStarsMods::Hex("554889e541574156415541545350")) ||
            (rva==0xc720 && verified_prefix==JStarsMods::Hex("554889e54157415653504989fe31c0"));
        admitted = admitted || (rva==0xbf3f0 &&
            verified_prefix==JStarsMods::Hex("554889e54156534883ec10c5fa1145ec"));
        Require(admitted,"hook site/prefix has not been decoded and admitted");
        Require(rva<=module_size && verified_prefix.size()<=module_size-rva &&
                base<=UINTPTR_MAX-module_size,"hook outside module");
        // Read admission is independent of the eventual transaction, so a bad
        // pointer is rejected before inspecting expected bytes.
        for(size_t offset=0;offset<verified_prefix.size();) {
            MEMORY_BASIC_INFORMATION m{};
            auto address=base+rva+offset;
            Require(VirtualQuery(reinterpret_cast<void*>(address),&m,sizeof(m))==sizeof(m) &&
                m.State==MEM_COMMIT && !(m.Protect&(PAGE_NOACCESS|PAGE_GUARD)),"inaccessible hook prefix");
            auto p=m.Protect&0xff;
            Require(p==PAGE_EXECUTE_READ || p==PAGE_EXECUTE_READWRITE || p==PAGE_EXECUTE_WRITECOPY,"hook prefix must be executable");
            offset+=std::min(verified_prefix.size()-offset,reinterpret_cast<uintptr_t>(m.BaseAddress)+m.RegionSize-address);
        }
        Require(std::memcmp(reinterpret_cast<void*>(base+rva),verified_prefix.data(),verified_prefix.size())==0,"hook original bytes mismatch");
        const bool relocate_call=battle_phase_call||channel_call||friendly_input_call||battle_driver_call||
            battle_clock_call||support_duration_call||cpu_plan_call||bgm_title_call||stamina_delta_call;
        const size_t relocated_size=verified_prefix.size()+(relocate_call?11:0)
                                   +(duel_resource_start?6:0)
                                   +((movie_destructor||clone_marker_destructor||sound_stream_destructor)?3:0)+((hud_draw_branch||clone_hit_event_branch||cloak_model_release)?14:0);
        const size_t bytes=relocated_size+14;
        auto p=static_cast<unsigned char*>(VirtualAlloc(nullptr,bytes,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
        Require(p,"hook trampoline allocation failed");
        if(relocate_call){
            size_t call_offset=13;
            if(battle_phase_call)call_offset=7;
            if(battle_clock_call)call_offset=10;
            if(friendly_input_call||support_duration_call||cpu_plan_call||bgm_title_call)call_offset=9;
            constexpr unsigned char absolute_call[]={0xff,0x15,2,0,0,0,0xeb,8};
            auto target=base+0x16890;
            if(channel_call)target=base+(rva==0x1a39c0?0x1ac4e0:0x2bc070);
            if(friendly_input_call)target=base+0x2af5a0;
            if(battle_driver_call)target=base+0xd3790;
            if(support_duration_call)target=base+0x8a3a0;
            if(cpu_plan_call)target=base+0x15f50;
            if(bgm_title_call)target=base+0x274380;
            if(stamina_delta_call)target=base+0x3c580;
            std::memcpy(p,verified_prefix.data(),call_offset);
            std::memcpy(p+call_offset,absolute_call,sizeof(absolute_call));
            std::memcpy(p+call_offset+sizeof(absolute_call),&target,sizeof(target));
            std::memcpy(p+call_offset+16,verified_prefix.data()+call_offset+5,
                        verified_prefix.size()-call_offset-5);
        }else if(duel_resource_start){
            // Replay the native load of the stack-cookie pointer into R14.
            constexpr size_t load_offset=13;
            const auto slot=base+0x7e3dd8;
            constexpr unsigned char mov_absolute[]={0x49,0xbe};
            constexpr unsigned char load_pointer[]={0x4d,0x8b,0x36};
            std::memcpy(p,verified_prefix.data(),load_offset);
            std::memcpy(p+load_offset,mov_absolute,sizeof(mov_absolute));
            std::memcpy(p+load_offset+2,&slot,8);
            std::memcpy(p+load_offset+10,load_pointer,sizeof(load_pointer));
        }else if(movie_destructor||clone_marker_destructor||sound_stream_destructor){
            // Relocate the destructor's LEA RAX of the base vtable.
            const size_t lea_offset=clone_marker_destructor?10:9;
            const auto vtable=base+(sound_stream_destructor?0x7d4310:clone_marker_destructor?0x7ba690:0x7c69f0);
            std::memcpy(p,verified_prefix.data(),lea_offset);
            p[lea_offset]=0x48;
            p[lea_offset+1]=0xb8;
            std::memcpy(p+lea_offset+2,&vtable,sizeof(vtable));
        }else if(clone_hit_event_branch||cloak_model_release){
            // Both empty-object guards return through the native epilogue.
            const size_t comparison_end=cloak_model_release?13:12;
            std::memcpy(p,verified_prefix.data(),comparison_end);
            p[comparison_end]=0x75;
            p[comparison_end+1]=14;
            AbsoluteJump(p+comparison_end+2,base+(cloak_model_release?0x11142:0x973b));
        }else if(hud_draw_branch){
            // Invert the original JAE to skip the absolute jump on fallthrough.
            constexpr size_t comparison_end=13;
            std::memcpy(p,verified_prefix.data(),comparison_end);
            p[comparison_end]=0x72;
            p[comparison_end+1]=14;
            AbsoluteJump(p+comparison_end+2,base+rva+verified_prefix.size()+7);
        }else{
            std::memcpy(p,verified_prefix.data(),verified_prefix.size());
        }
        AbsoluteJump(p+relocated_size,base+rva+verified_prefix.size());
        DWORD previous;
        if(!VirtualProtect(p,bytes,PAGE_EXECUTE_READ,&previous) || !FlushInstructionCache(GetCurrentProcess(),p,bytes)) {
            VirtualFree(p,0,MEM_RELEASE);throw std::runtime_error("Training trampoline sealing failed");
        }
        trampoline_=p;length_=bytes;
        std::vector<unsigned char> after(verified_prefix.size(),0x90);
        AbsoluteJump(after.data(),callback);
        return {"training:verified-entry-hook",rva,verified_prefix,std::move(after)};
    }
    uintptr_t Original()const{return reinterpret_cast<uintptr_t>(trampoline_);}
    size_t Size()const{return length_;}
};
}
