// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_health_hooks.hpp"
#include "rollback_step_capture.hpp"

namespace JStarsRollbackHealthTrace {
struct Format {
    using Step=JStarsRollbackHealthHooks::Step;
    using Failure=JStarsRollbackHealthHooks::Failure;
    using Source=JStarsRollbackHealthHooks::Source;
    static constexpr auto Schema="jstars.rollback.health-steps.v6";
    static constexpr auto FilePrefix=L"rollback-health-steps-";

    static constexpr std::array RejectionNames{
        "identity","actor_index","scene","registration","roster","health_fields",
        "binding_changed","health_contract","busy"
    };
    static_assert(RejectionNames.size()==static_cast<size_t>(Failure::HealthContract)+1);

    static bool Accepted(const Step& step)noexcept{return step.failure==Failure::None;}
    static size_t RejectionIndex(const Step& step)noexcept{return static_cast<size_t>(step.failure)-1;}

    static nlohmann::json Encode(const Step& step){
        nlohmann::json row={{"actor",step.actor},{"team",step.team},
                           {"before",step.before},{"after",step.after}};
        if(step.source==Source::Recovery){
            row["source"]="recovery";
            row["delta"]=step.recovery_delta;
        }else if(step.source==Source::Reconcile){
            row["source"]="reconcile";
            row["caller_return_rva"]=step.caller_return_rva;
        }else{
            row["source"]="damage";
            row["damage"]=step.damage;
            row["recoverable_damage"]=step.recoverable_damage;
            row["result"]=step.result;
            const auto& origin=step.origin;
            row["caller_returns"]=nlohmann::json::array();
            for (unsigned i=0; i<origin.count && i<origin.returns.size(); ++i)
                row["caller_returns"].push_back(origin.returns[i]);
            row["fighter_message"]=origin.has_message ? nlohmann::json{
                {"header",origin.message_header},{"same_fighter",origin.same_fighter}} : nlohmann::json(nullptr);
            row["contact_batch"] = nullptr;
            const auto& batch = step.contacts;
            if (batch.observed) {
                auto terms = nlohmann::json::array();
                for (size_t i=0; i<batch.count; ++i) {
                    const auto& t = batch.terms.at(i);
                    terms.push_back({{"source_slot",t.source_slot},{"type",t.type},{"variant",t.variant},
                        {"base",{t.hp,t.recoverable,t.stamina}},{"computed",{t.computed_hp,t.computed_recoverable}},
                        {"scale_bits",t.scaled?nlohmann::json{t.attack_scale,t.defense_scale}:nlohmann::json(nullptr)}});
                }
                row["contact_batch"] = {{"terms",std::move(terms)},{"suppressed",batch.suppressed},
                    {"hp_sum",batch.hp_sum},{"recoverable_sum",batch.recoverable_sum},{"stamina_debit",batch.stamina_debit},
                    {"stamina_before",batch.stamina_before},{"spend_eligible",batch.spend_eligible},{"double_spend",batch.double_spend}};
                auto& encoded = row["contact_batch"];
                encoded["queue"] = {batch.context,batch.owner};
                const auto& s=batch.survival;
                encoded["survival"] = s.observed ? nlohmann::json{
                    {"descriptor_guard",s.descriptor_guard},{"ignores_guard",s.ignores_guard},
                    {"mode",s.mode},{"accumulated",s.accumulated},{"skill",s.skill}} : nlohmann::json(nullptr);
            }
        }
        return row;
    }
};

using Recorder=JStarsRollbackStepCapture::Recorder<Format,16384>;
inline constexpr size_t Capacity=Recorder::Capacity;
inline bool Start(const std::filesystem::path& path,unsigned rate)noexcept{return Recorder::Start(path,rate);}
inline void Record(const Format::Step& step)noexcept{Recorder::Record(step);}
inline bool Flush()noexcept{return Recorder::Flush();}
}
