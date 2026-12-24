// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <string_view>

namespace JStarsTraining {
struct QuickChoice {
    int id;
    std::u16string_view name;
};

// CUSA01593 01.02 map previews and the 39-fighter table at 0x53c970.
inline constexpr std::array<QuickChoice,39> QuickFighters{{
    {0,u"Luffy"}, {1,u"Ace"}, {2,u"Hancock"}, {3,u"Akainu"},
    {4,u"Naruto"}, {5,u"Sasuke"}, {6,u"Madara"}, {7,u"Goku"},
    {8,u"Frieza"}, {9,u"Vegeta"}, {10,u"Yusuke"}, {11,u"Toguro"},
    {12,u"Hiei"}, {13,u"Toriko"}, {14,u"Zebra"}, {15,u"Ichigo"},
    {16,u"Aizen"}, {17,u"Gon"}, {18,u"Killua"}, {22,u"Kenshin"},
    {23,u"Shishio"}, {24,u"Seiya"}, {25,u"Kenshiro"}, {26,u"Raoh"},
    {27,u"Oga & Baby Beel"}, {28,u"Gintoki"}, {29,u"Medaka"},
    {30,u"Ryotsu"}, {31,u"Arale & Gatchan"}, {32,u"Koro-sensei"},
    {33,u"Saiki"}, {34,u"Momotaro"}, {35,u"Bo-Bobo"}, {36,u"Tsuna & Reborn"},
    {37,u"Luckyman"}, {38,u"Taro"}, {39,u"Jonathan"}, {40,u"Joseph"}, {41,u"Nūbē"}
}};
inline constexpr std::array<QuickChoice,13> QuickAssists{{
    {200,u"Neuro"}, {201,u"Kumagawa"}, {202,u"Rukia"}, {203,u"Lala"},
    {204,u"Hisoka"}, {205,u"Edajima"}, {206,u"Kagura & Sadaharu"}, {207,u"Jaguar"},
    {209,u"Kuroko"}, {210,u"Sket Dan"}, {211,u"Chitoge"}, {212,u"Allen"}, {213,u"Hinata"}
}};
inline constexpr std::array<QuickChoice,12> QuickStages{{
    {0,u"Planet Namek"}, {1,u"Hidden Leaf Village"}, {2,u"Alabasta"},
    {3,u"Vegetable Sky"}, {4,u"Penguin Village"}, {5,u"Katsushika"},
    {6,u"Sanctuary"}, {7,u"Soul Society"}, {8,u"Juppongatana HQ"},
    {9,u"Dark Tournament Arena"}, {10,u"Otokojuku"}, {11,u"Yoshiwara"}
}};

struct QuickSelection {
    static constexpr size_t StageRow=6, ConfirmRow=7;
    static constexpr std::array<std::u16string_view,7> RowNames{
        u"Red Team Slot 1: ",u"Red Team Slot 2: ",u"Red Team Slot 3: ",
        u"Blue Team Slot 1: ",u"Blue Team Slot 2: ",u"Blue Team Slot 3: ",u"Stage: "};
    // Native character-select seat order is Red 1, Red 2, Blue 1, Blue 2, Red Assist, Blue Assist.
    static constexpr std::array<size_t,6> NativeSeats{0,1,4,2,3,5};
    static constexpr std::array<int,6> ConfigRecords{0,2,4,1,3,5};
    std::array<int,7> selected{};

    static constexpr bool Assist(size_t row){return row==2 || row==5;}
    static constexpr bool Optional(size_t row){return row<StageRow && row%3!=0;}
    static std::u16string_view Name(size_t row,int id){
        if(id<0 && Optional(row))return u"None";
        if(row==StageRow){
            for(const auto& option:QuickStages)if(option.id==id)return option.name;
            return u"Current stage";
        }
        for(const auto& option:QuickFighters)if(option.id==id)return option.name;
        if(Assist(row))for(const auto& option:QuickAssists)if(option.id==id)return option.name;
        return u"Current character";
    }
    void Cycle(size_t row,int direction){
        if(row>=ConfirmRow || (direction!=1 && direction!=-1))return;
        std::array<int,1+QuickFighters.size()+QuickAssists.size()> choices{};
        size_t count=0;
        if(Optional(row))choices[count++]=-1;
        if(row==StageRow){
            for(const auto& stage:QuickStages)choices[count++]=stage.id;
        }else{
            for(const auto& fighter:QuickFighters)choices[count++]=fighter.id;
            if(Assist(row))for(const auto& assist:QuickAssists)choices[count++]=assist.id;
        }
        const auto end=choices.begin()+count;
        const auto current=std::find(choices.begin(),end,selected[row]);
        const auto index=current==end?(direction>0?count-1:0):size_t(current-choices.begin());
        selected[row]=choices[(index+(direction>0?1:count-1))%count];
    }
};
}
