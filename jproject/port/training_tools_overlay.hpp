// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "training_runtime.hpp"
#include "imgui.h"
#include "imgui/imgui_layer.h"

namespace JStarsOnline {
class ChannelFormatOverlay final : public ImGui::Layer {
    static unsigned Current() {
        const auto display=channel_display.load();
        return GetTickCount64()-channel_seen_ms.load()<=250?display:0;
    }
public:
    bool ShouldKeepDrawing() override {return Current()!=0;}
    void Draw() override {
        const auto display=Current();
        if(!display)return;
        const unsigned state=display-1;
        const bool selected=(state&4)!=0;
        const auto* viewport=ImGui::GetMainViewport();
        const auto& p=viewport->Pos;
        const auto& s=viewport->Size;
        const float scale=std::min(s.x/1280.f,s.y/720.f);
        const float cx=p.x+s.x*.5f;
        const float y=p.y+s.y*.5f+((state>=8)?65.f:135.f)*scale;
        auto& draw=*ImGui::GetForegroundDrawList();
        const auto bg=selected?IM_COL32(117,98,16,245):IM_COL32(27,27,29,245);
        draw.AddRectFilled({cx-365*scale,y},{cx+365*scale,y+42*scale},bg,2.f);
        auto label=[&](float x,const char* text){
            draw.AddText(ImGui::GetFont(),23*scale,{cx+x*scale,y+7*scale},IM_COL32_WHITE,text);
        };
        label(-350,"Match Format");
        label(-75,"<");
        label(115,(state&3)==2?"Default":(state&3)==1?"1v1":"2v2 Tag");
        label(330,">");
    }
};
}

namespace JStarsTraining {
class TrainingToolsOverlay final : public ImGui::Layer {
    static void DrawFighter(ImDrawList& draw,ImVec2 pos,const char* player,FighterSample sample) {
        const char* name="Unclassified";
        ImU32 color=IM_COL32(205,208,216,255);
        switch(ClassifyFighterState(sample.action,sample.animation)){
        case FighterState::Ready:name="Ready / Guard";color=IM_COL32(104,232,149,255);break;
        case FighterState::Movement:name="Movement";color=IM_COL32(95,200,255,255);break;
        case FighterState::Attack:name="Attack";color=IM_COL32(255,135,119,255);break;
        case FighterState::Recovery:name="Recovery";color=IM_COL32(255,206,101,255);break;
        case FighterState::Unknown:break;
        }
        char line[88];
        if(sample.action<0)std::snprintf(line,sizeof(line),"%s  No sample",player);
        else std::snprintf(line,sizeof(line),"%s  %s  [%d / %d]",player,name,sample.action,sample.animation);
        draw.AddText(pos,color,line);
    }

    static void DrawAttacks(ImDrawList& draw,ImVec2 origin,const TrainingToolFrame& frame) {
        constexpr float width=248.f,height=162.f;
        const ImVec2 canvas{origin.x+8.f,origin.y+28.f};
        const ImVec2 canvas_end{canvas.x+width,canvas.y+height};
        draw.AddRectFilled(origin,{canvas_end.x+8,canvas_end.y+8},IM_COL32(16,18,24,225),6.f);
        draw.AddText({canvas.x,origin.y+7},IM_COL32_WHITE,"Collision volumes (top view)");
        if(!frame.attack_count){
            draw.AddText({canvas.x,canvas.y+6},IM_COL32(200,200,200,255),"No sampled volumes");
            return;
        }
        const auto& first=frame.attacks[0];
        const size_t center=first.kind==AttackShapeKind::Box?16:0;
        const float x=first.values[center],z=first.values[center+2];
        constexpr float pixels_per_unit=9.f;
        auto point=[&](float px,float pz){
            return ImVec2{canvas.x+width*.5f+(px-x)*pixels_per_unit,
                          canvas.y+height*.5f-(pz-z)*pixels_per_unit};
        };
        draw.PushClipRect(canvas,canvas_end,true);
        draw.AddLine({canvas.x,canvas.y+height*.5f},{canvas_end.x,canvas.y+height*.5f},IM_COL32(140,145,160,80));
        draw.AddLine({canvas.x+width*.5f,canvas.y},{canvas.x+width*.5f,canvas_end.y},IM_COL32(140,145,160,80));
        for(size_t i=0;i<frame.attack_count;++i){
            const auto& shape=frame.attacks[i];
            const auto& v=shape.values;
            const ImU32 color=shape.fighter_body?IM_COL32(102,192,255,235):IM_COL32(255,111,105,235);
            if(shape.kind==AttackShapeKind::Box){
                std::array<ImVec2,8> corners;
                for(unsigned corner=0;corner<corners.size();++corner){
                    float px=v[16],pz=v[18];
                    for(unsigned axis=0;axis<3;++axis){
                        const float half=v[axis]*(corner&(1u<<axis)?1.f:-1.f);
                        px+=v[4+axis*4]*half;pz+=v[6+axis*4]*half;
                    }
                    corners[corner]=point(px,pz);
                }
                for(unsigned corner=0;corner<corners.size();++corner)
                    for(unsigned axis=0;axis<3;++axis)
                        if(!(corner&(1u<<axis)))
                            draw.AddLine(corners[corner],corners[corner|(1u<<axis)],color);
                continue;
            }
            const auto a=point(v[0],v[2]),b=point(v[4],v[6]);
            draw.AddLine(a,b,color,2.f);
            if(shape.kind==AttackShapeKind::Capsule){
                const float radius=v[8]*pixels_per_unit;
                draw.AddCircle(a,radius,color);
                draw.AddCircle(b,radius,color);
                const float dx=b.x-a.x,dy=b.y-a.y,length=std::hypot(dx,dy);
                if(length>.001f){
                    const float nx=-dy*radius/length,ny=dx*radius/length;
                    draw.AddLine({a.x+nx,a.y+ny},{b.x+nx,b.y+ny},color);
                    draw.AddLine({a.x-nx,a.y-ny},{b.x-nx,b.y-ny},color);
                }
            }
        }
        draw.PopClipRect();
        draw.AddText({canvas.x+5,canvas_end.y-17},IM_COL32(255,111,105,255),"Attack");
        draw.AddText({canvas.x+58,canvas_end.y-17},IM_COL32(102,192,255,255),"Fighter body");
    }
public:
    bool ShouldKeepDrawing() override {return Live::tools_requested.load() || Live::dummy_tape_running.load();}

    void Draw() override {
        const auto frame=Live::ReadTrainingToolFrame();
        const auto tape=Live::ActiveDummyTape();
        if(!frame.settings.action_states && !frame.settings.hitboxes &&
           frame.settings.speed!=TrainingSpeed::FrameStep && tape==TapeMode::Idle)return;
        auto& draw=*ImGui::GetForegroundDrawList();
        const auto pos=ImGui::GetMainViewport()->Pos;
        ImVec2 origin{pos.x+16,pos.y+112};
        if(tape!=TapeMode::Idle){
            draw.AddRectFilled(origin,{origin.x+264,origin.y+25},IM_COL32(16,18,24,225),6.f);
            const bool recording=tape==TapeMode::Recording;
            draw.AddText({origin.x+8,origin.y+5},recording?IM_COL32(255,111,105,255):IM_COL32_WHITE,
                         recording?"Recording dummy   P1 controls dummy":"Playing dummy recording");
            origin.y+=31;
        }
        if(frame.settings.action_states){
            draw.AddRectFilled(origin,{origin.x+264,origin.y+54},IM_COL32(16,18,24,225),6.f);
            DrawFighter(draw,{origin.x+8,origin.y+8},"P1",frame.fighters[0]);
            DrawFighter(draw,{origin.x+8,origin.y+31},"CPU",frame.fighters[1]);
            origin.y+=60;
        }
        if(frame.settings.speed==TrainingSpeed::FrameStep){
            draw.AddRectFilled(origin,{origin.x+264,origin.y+25},IM_COL32(16,18,24,225),6.f);
            draw.AddText({origin.x+8,origin.y+5},IM_COL32_WHITE,"Frame by frame   D-Pad Right");
            origin.y+=31;
        }
        if(frame.settings.hitboxes)DrawAttacks(draw,origin,frame);
    }
};
}
