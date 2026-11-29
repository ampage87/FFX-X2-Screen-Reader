// Offline checks for the Sphere Grid auto-advance planner (pure core).
// Build: cl /std:c++17 /DFFX_ADVANCE_CORE_ONLY sphere_advance_core_test.cpp ..\sphere_advance.cpp
#include "../sphere_advance.hpp"
#include "../sphere_sections_data.hpp"
#include "sphere_advance_standard.inc"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
namespace ffx {
// Same layout check as sphere_sections.cpp, kept here so the core links alone.
std::vector<int> sphereSections(const GridSnapshot& grid) {
    if(grid.nodes.size()!=sphereSectionSites.size()) return {};
    std::vector<int> sections;
    for(size_t i=0;i<grid.nodes.size();++i) {
        if(grid.nodes[i].x!=sphereSectionSites[i].x || grid.nodes[i].y!=sphereSectionSites[i].y) return {};
        sections.push_back(sphereSectionSites[i].section);
    }
    return sections;
}
}
using namespace ffx;
static int failures=0;
static void check(bool ok,const char* why) {if(!ok) {std::fprintf(stderr,"FAIL: %s\n",why);++failures;}}

static GridSnapshot standardGrid(int character) {
    GridSnapshot g;g.nodes.resize(std::size(advanceStandardNodes));
    for(size_t i=0;i<g.nodes.size();++i) {
        const auto& f=advanceStandardNodes[i];auto& n=g.nodes[i];
        n.valid=true;n.x=f.x;n.y=f.y;n.flags=f.flags;n.ability=f.ability;n.locked=f.locked;n.sphere=f.sphere;n.name=f.name;
    }
    for(const auto& l:advanceStandardLinks) g.links.push_back({l[0],l[1],0});
    g.character=character;g.positions.fill(0);
    for(int c=0;c<7;++c) g.positions[c]=sphereSectionStarts[c];
    g.levels.fill(0);g.levels[character]=255;g.selected=g.positions[character];
    return g;
}
struct Run {unsigned skipped=0,forks=0,tips=0,returns=0,steps=0,activations=0,levels=0,keyAsks=0;AdvanceKind stop=AdvanceKind::StopUnknown;std::vector<unsigned> firstBranch;};
static Run walk(GridSnapshot g,SphereStock stock) {
    Run run;AdvanceChoices choices;
    for(unsigned guard=0;guard<2000;++guard) {
        const unsigned before=g.levels[g.character];
        auto plan=sphereAdvancePlan(g,stock,choices);
        if(plan.kind==AdvanceKind::Fork) {
            ++run.forks;run.firstBranch.push_back(plan.branches.front().nodes);
            choices.forkAt=plan.at;choices.chosen=plan.branches.front().first;continue;
        }
        if(plan.kind==AdvanceKind::AskKey) {++run.keyAsks;choices.declinedLocks.push_back(plan.target);continue;}
        if((plan.kind==AdvanceKind::StopRare || plan.kind==AdvanceKind::StopMissing) && plan.target!=plan.at &&
            std::find(choices.walkPast.begin(),choices.walkPast.end(),plan.target)==choices.walkPast.end()) {
            ++run.skipped;choices.walkPast.push_back(plan.target);continue; // player presses F again
        }
        if(!sphereAdvanceApply(g,stock,plan)) {run.stop=plan.kind;break;}
        run.levels+=before-g.levels[g.character];
        if(plan.activate>=0) ++run.activations;
        if(plan.kind==AdvanceKind::ActivateTip) ++run.tips;
        if(plan.kind==AdvanceKind::Return) ++run.returns;
        if(plan.kind==AdvanceKind::Step) ++run.steps;
    }
    return run;
}
static SphereStock plenty() {
    SphereStock s;for(unsigned id:{PowerSphere,ManaSphere,SpeedSphere,AbilitySphere}) s[id]=999;return s;
}

int main() {
    // 1. Tidus from the start: Empty #0, walk to Empty #2 then Cheer #3.
    {
        auto g=standardGrid(0);auto stock=plenty();
        auto p=sphereAdvancePlan(g,stock);
        check(p.kind==AdvanceKind::Step && p.target==2 && p.activate<0,"Tidus first step walks to the empty node #2");
        check(std::find(p.passedLocks.begin(),p.passedLocks.end(),1)!=p.passedLocks.end(),"Lv. 1 Lock #1 is passed without a key");
        sphereAdvanceApply(g,stock,p);
        p=sphereAdvancePlan(g,stock);
        check(p.kind==AdvanceKind::Step && p.target==3 && p.activate==3 && p.sphere==AbilitySphere,"next step activates Cheer with an Ability Sphere");
    }
    // 2. Key in stock: ask once, then pass after declining.
    {
        auto g=standardGrid(0);auto stock=plenty();stock[0x2051]=1;
        auto p=sphereAdvancePlan(g,stock);
        check(p.kind==AdvanceKind::AskKey && p.target==1,"a held Lv. 1 Key Sphere stops at lock #1 to ask");
        AdvanceChoices c;c.declinedLocks={1};
        p=sphereAdvancePlan(g,stock,c);
        check(p.kind==AdvanceKind::Step && p.target==2,"declining the key carries on");
    }
    // 3. Fork at MP +20 #11: Extract Speed branch (#828 Empty, #829) is 2 nodes, 2 levels, recommended.
    {
        auto g=standardGrid(0);g.positions[0]=11;
        for(auto& l:g.links) if((l.a==9 && l.b==11) || (l.a==11 && l.b==9)) l.travelled=1;
        g.nodes[11].activated=1;
        auto p=sphereAdvancePlan(g,plenty());
        check(p.kind==AdvanceKind::Fork && p.branches.size()==2,"MP +20 #11 is a two-way fork");
        if(p.kind==AdvanceKind::Fork && !p.branches.empty()) {
            const auto& b=p.branches.front();
            check(b.first==828 && b.nodes==2 && b.shape==AdvanceShape::DeadEnd,"Extract Speed branch is recommended: 2 nodes, dead end");
            check(b.levels==2,"Extract Speed branch costs 1 level in and 1 back (tip activated from #828)");
            check(b.abilities.size()==1 && b.abilities[0]==829,"branch lists Extract Speed");
            check(p.branches.back().first==12 && p.branches.back().continuesPath,"Strength +1 #12 continues Tidus's path");
        }
    }
    // 4. Out of the needed sphere: stop before moving.
    {
        auto g=standardGrid(0);auto stock=plenty();stock[AbilitySphere]=0;
        g.positions[0]=2;for(auto& l:g.links) if((l.a==0 && l.b==2) || (l.a==2 && l.b==0)) l.travelled=1;
        auto p=sphereAdvancePlan(g,stock);
        check(p.kind==AdvanceKind::StopMissing && p.target==3 && p.sphere==AbilitySphere,"no Ability Sphere stops before Cheer");
    }
    // 5. No levels: stop, but report the next node.
    {
        auto g=standardGrid(0);g.levels[0]=0;
        auto p=sphereAdvancePlan(g,plenty());
        check(p.kind==AdvanceKind::StopLevels && p.target==2,"no Sphere Levels stops with the next node named");
    }
    // 5b. No levels, but the next node is linked: activate it, then stop.
    {
        auto g=standardGrid(0);g.levels[0]=0;g.positions[0]=2;
        for(auto& l:g.links) if((l.a==0 && l.b==2) || (l.a==2 && l.b==0)) l.travelled=1;
        auto p=sphereAdvancePlan(g,plenty());
        check(p.kind==AdvanceKind::StopLevels && p.activate==3 && p.sphere==AbilitySphere,"0 levels still activates linked Cheer");
    }
    // 5c. Standing on a node walked past for lack of a sphere: plan onward.
    {
        auto g=standardGrid(0);auto stock=plenty();stock[AbilitySphere]=0;
        g.positions[0]=2;for(auto& l:g.links) if((l.a==0 && l.b==2) || (l.a==2 && l.b==0)) l.travelled=1;
        AdvanceChoices c;c.walkPast={3};
        auto p=sphereAdvancePlan(g,stock,c);
        check(p.kind==AdvanceKind::Step && p.target==3,"walking past Cheer moves onto it");
        sphereAdvanceApply(g,stock,p);
        p=sphereAdvancePlan(g,stock,c);
        check(!(p.kind==AdvanceKind::StopMissing && p.target==3),"on the walked-past node, plan onward instead of stopping there");
    }
    // 6. Yuna's starting Esuna and Cure are activated but never walked: that
    // spur holds nothing, so there is no fork and she heads down the main path.
    {
        auto g=standardGrid(1);g.nodes[336].activated|=2;g.nodes[335].activated|=2;
        auto p=sphereAdvancePlan(g,plenty());
        check(p.kind!=AdvanceKind::Fork,"an activated, unwalked spur is not offered as a fork branch");
        check(p.target==342,"Yuna heads down to Empty node #342");
    }
    // 7. Whole-area runs with plenty of spheres: every area finishes cleanly.
    const char* names[]={"Tidus","Yuna","Auron","Kimahri","Wakka","Lulu","Rikku"};
    for(int c=0;c<7;++c) {
        const auto run=walk(standardGrid(c),plenty());
        std::printf("%-8s forks %2u tips %2u returns %2u steps %3u activations %3u levels %3u key-asks %u walked-past %u stop %d\n",
            names[c],run.forks,run.tips,run.returns,run.steps,run.activations,run.levels,run.keyAsks,run.skipped,static_cast<int>(run.stop));
        check(run.stop==AdvanceKind::StopEnd || run.stop==AdvanceKind::StopLocked,"area run ends at its natural end");
        check(run.steps>30,"area run covers the starting area");
    }
    if(failures) {std::fprintf(stderr,"%d failure(s)\n",failures);return 1;}
    std::puts("sphere_advance_core_test: all checks passed");
    return 0;
}
