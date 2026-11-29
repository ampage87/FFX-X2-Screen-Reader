// Sphere Grid auto-advance planning and preview. Pure planning over a copied
// GridSnapshot; see sphere_advance.hpp and Docs/features/menus/sphere_auto_advance.md.
#include "sphere_advance.hpp"
#include "sphere_sections_data.hpp"
#ifndef FFX_ADVANCE_CORE_ONLY
#include "sphere_owned.hpp"
#include "events.hpp"
#include "sphere_drive.hpp"
#include <atomic>
#endif
#include <algorithm>
#include <functional>
#include <queue>
namespace ffx {
namespace {
constexpr unsigned BranchCap=40;
struct Graph {
    const GridSnapshot& grid;
    unsigned bit=0;int at=-1;
    std::vector<std::vector<std::pair<int,size_t>>> adjacent;
    std::vector<int> section;
    explicit Graph(const GridSnapshot& g):grid(g),adjacent(g.nodes.size()) {
        if(g.character<0 || g.character>=7) return;
        bit=1u<<g.character;at=g.positions[g.character];
        for(size_t i=0;i<g.links.size();++i) {
            const auto& e=g.links[i];
            if(e.a<0 || e.b<0 || static_cast<size_t>(e.a)>=g.nodes.size() || static_cast<size_t>(e.b)>=g.nodes.size()) continue;
            adjacent[e.a].push_back({e.b,i});adjacent[e.b].push_back({e.a,i});
        }
        section=sphereSections(g);
    }
    bool ok() const {return bit && at>=0 && static_cast<size_t>(at)<grid.nodes.size() && grid.nodes[at].valid;}
    bool valid(int i) const {return i>=0 && static_cast<size_t>(i)<grid.nodes.size() && grid.nodes[i].valid;}
    bool travelled(size_t link) const {return (grid.links[link].travelled&bit)!=0;}
    bool visited(int i) const {
        if(i==at) return true;
        for(const auto& [next,link]:adjacent[i]) {(void)next;if(travelled(link)) return true;}
        return false;
    }
    bool needs(int i) const {
        const auto& n=grid.nodes[i];
        return n.valid && !n.locked && (n.flags || n.ability) && !(n.activated&bit);
    }
    bool continues(int from,int to) const {
        if(section.empty() || section[from]<0 || section[to]!=section[from]) return false;
        return sphereSectionSites[to].depth>sphereSectionSites[from].depth;
    }
};
unsigned have(const SphereStock& stock,unsigned id) {const auto f=stock.find(id);return f==stock.end()?0:f->second;}
AdvanceBranch measure(const Graph& g,int fork,int first,const SphereStock& stock) {
    AdvanceBranch b;b.first=first;b.continuesPath=g.continues(fork,first);
    std::vector<int> parent(g.grid.nodes.size(),-2),order;
    std::queue<int> pending;pending.push(first);parent[first]=fork;
    bool capped=false;
    while(!pending.empty()) {
        const int u=pending.front();pending.pop();order.push_back(u);
        if(order.size()>=BranchCap) {capped=true;break;}
        for(const auto& [v,link]:g.adjacent[u]) {
            (void)link;if(v==fork || !g.valid(v) || parent[v]!=-2) continue;
            if(g.grid.nodes[v].locked) {if(b.lock<0) b.lock=v;continue;}
            if(g.visited(v)) {if(b.rejoin<0) b.rejoin=v;continue;}
            parent[v]=u;pending.push(v);
        }
    }
    b.nodes=static_cast<unsigned>(order.size());
    for(int u:order) if(g.needs(u)) {
        ++b.activations;const auto sphere=g.grid.nodes[u].sphere;
        ++b.spheres[sphere];if(!sphereAdvanceStandard(sphere)) b.rare=true;
        if(g.grid.nodes[u].ability) b.abilities.push_back(u);
    }
    for(const auto& [id,count]:b.spheres) if(sphereAdvanceStandard(id) && have(stock,id)<count) b.affordable=false;
    if(b.lock>=0 && g.grid.nodes[b.lock].sphere && have(stock,g.grid.nodes[b.lock].sphere)) b.keyAhead=true;
    b.shape=capped?AdvanceShape::Long:b.rejoin>=0?AdvanceShape::Rejoins:b.lock>=0?AdvanceShape::EndsAtLock:AdvanceShape::DeadEnd;
    // Levels: a node must be stood on when something below it needs a sphere
    // (activation reaches linked nodes). New links cost one level each; each
    // walk back is a single Move over travelled links, a quarter level per
    // link rounded up per Move, exactly as native 656160 spends.
    std::vector<std::vector<int>> children(g.grid.nodes.size());
    for(int u:order) if(u!=first && parent[u]>=0) children[parent[u]].push_back(u);
    std::function<bool(int)> below=[&](int u) {
        for(int c:children[u]) if(g.needs(c) || below(c)) return true;
        return false;
    };
    std::vector<int> leaves;std::vector<unsigned> depth(g.grid.nodes.size(),0);
    unsigned stood=0;
    std::function<void(int,unsigned)> walk=[&](int u,unsigned d) {
        depth[u]=d;++stood;bool deeper=false;
        for(int c:children[u]) if(below(c)) {deeper=true;walk(c,d+1);}
        if(!deeper) leaves.push_back(u);
    };
    if(below(first)) walk(first,1);
    if(stood) {
        // Return from each leaf to where the next leaf's path branches, then home.
        unsigned levels=stood;
        for(size_t i=0;i<leaves.size();++i) {
            unsigned back=depth[leaves[i]];
            if(i+1<leaves.size()) {
                // Distance to the lowest common ancestor with the next leaf.
                std::vector<int> chain;for(int u=leaves[i+1];u>=0 && u!=fork;u=parent[u]) chain.push_back(u);
                for(int u=leaves[i];u>=0 && u!=fork;u=parent[u]) if(std::find(chain.begin(),chain.end(),u)!=chain.end()) {back=depth[leaves[i]]-depth[u];break;}
            }
            levels+=(back+3)/4;
        }
        b.levels=levels;
    }
    return b;
}
int rank(const AdvanceBranch& b) {
    if(b.continuesPath) return 9;
    if(b.shape==AdvanceShape::Long) return 8;
    return b.shape==AdvanceShape::DeadEnd?0:b.shape==AdvanceShape::EndsAtLock?1:2;
}
// A branch is worth entering only for something to do there: a node that needs
// a sphere, an unexplored long stretch, or a lock the player holds the key for.
// Staying on the Standard path is not enough by itself: nodes that are already
// activated but never walked (a character's starting nodes) lead nowhere.
bool worthwhile(const AdvanceBranch& b) {return b.activations || b.shape==AdvanceShape::Long || b.keyAhead;}
}
bool sphereAdvanceStandard(unsigned item) {return item==PowerSphere || item==ManaSphere || item==SpeedSphere || item==AbilitySphere;}
SphereStock sphereAdvanceStock(const GridSnapshot& grid) {
    SphereStock stock;
#ifndef FFX_ADVANCE_CORE_ONLY
    for(unsigned id:{PowerSphere,ManaSphere,SpeedSphere,AbilitySphere}) stock[id]=sphereStock(id);
    for(const auto& node:grid.nodes) if(node.sphere && !stock.count(node.sphere)) stock[node.sphere]=sphereStock(node.sphere);
#else
    (void)grid;
#endif
    return stock;
}
std::vector<AdvanceBranch> sphereAdvanceBranches(const GridSnapshot& grid,int fork,const SphereStock& stock) {
    Graph g(grid);std::vector<AdvanceBranch> result;
    if(!g.ok() || !g.valid(fork)) return result;
    for(const auto& [next,link]:g.adjacent[fork]) {
        (void)link;if(!g.valid(next) || grid.nodes[next].locked || g.visited(next)) continue;
        auto b=measure(g,fork,next,stock);if(worthwhile(b)) result.push_back(std::move(b));
    }
    // One branch is the main path: the longest, preferring the one that goes
    // deeper along the character's Standard path on a tie. Section depth alone
    // is not enough, because side spurs also gain depth.
    if(result.size()>1) {
        auto main=std::max_element(result.begin(),result.end(),[](const AdvanceBranch& a,const AdvanceBranch& b) {
            if(a.nodes!=b.nodes) return a.nodes<b.nodes;
            return !a.continuesPath && b.continuesPath;
        });
        for(auto& b:result) b.continuesPath=&b==&*main;
    } else for(auto& b:result) b.continuesPath=false;
    std::stable_sort(result.begin(),result.end(),[](const AdvanceBranch& a,const AdvanceBranch& b) {
        if(rank(a)!=rank(b)) return rank(a)<rank(b);
        if(rank(a)==9) return a.nodes<b.nodes;
        if(a.levels!=b.levels) return a.levels<b.levels;
        if(a.abilities.empty()!=b.abilities.empty()) return !a.abilities.empty();
        return a.nodes<b.nodes;
    });
    return result;
}
AdvancePlan sphereAdvancePlan(const GridSnapshot& grid,const SphereStock& stock,const AdvanceChoices& choices) {
    AdvancePlan plan;Graph g(grid);
    if(!g.ok()) return plan;
    plan.at=g.at;
    const unsigned levels=grid.levels[grid.character];
    const auto& here=grid.nodes[g.at];
    const bool walkedPast=std::find(choices.walkPast.begin(),choices.walkPast.end(),g.at)!=choices.walkPast.end();
    if(g.needs(g.at) && sphereAdvanceStandard(here.sphere) && !walkedPast) {
        if(have(stock,here.sphere)) {plan.kind=AdvanceKind::ActivateHere;plan.target=plan.activate=g.at;plan.sphere=here.sphere;return plan;}
        plan.kind=AdvanceKind::StopMissing;plan.target=g.at;plan.sphere=here.sphere;return plan;
    }
    int askLock=-1;
    std::vector<AdvanceBranch> branches;
    for(const auto& [next,link]:g.adjacent[g.at]) {
        (void)link;if(!g.valid(next)) continue;
        const auto& node=grid.nodes[next];
        if(node.locked) {
            const bool declined=std::find(choices.declinedLocks.begin(),choices.declinedLocks.end(),next)!=choices.declinedLocks.end();
            if(node.sphere && have(stock,node.sphere) && !declined) {if(askLock<0) askLock=next;}
            else plan.passedLocks.push_back(next);
            continue;
        }
        if(g.visited(next)) continue;
        auto b=measure(g,g.at,next,stock);
        if(!worthwhile(b)) continue;
        const bool tip=b.nodes==1 && (b.shape==AdvanceShape::DeadEnd || b.shape==AdvanceShape::EndsAtLock) && g.needs(next);
        if(tip) {
            if(!sphereAdvanceStandard(node.sphere)) {plan.leftRare.push_back(next);continue;}
            if(!have(stock,node.sphere)) {plan.leftMissing.push_back(next);continue;}
            plan.kind=AdvanceKind::ActivateTip;plan.target=plan.activate=next;plan.sphere=node.sphere;return plan;
        }
        branches.push_back(std::move(b));
    }
    if(askLock>=0) {plan.kind=AdvanceKind::AskKey;plan.target=askLock;plan.sphere=grid.nodes[askLock].sphere;return plan;}
    if(branches.size()>1) {
        const bool chosen=choices.forkAt==g.at && std::any_of(branches.begin(),branches.end(),[&](const AdvanceBranch& b){return b.first==choices.chosen;});
        if(!chosen) {plan.kind=AdvanceKind::Fork;plan.target=g.at;plan.branches=sphereAdvanceBranches(grid,g.at,stock);return plan;}
        branches.erase(std::remove_if(branches.begin(),branches.end(),[&](const AdvanceBranch& b){return b.first!=choices.chosen;}),branches.end());
    }
    if(branches.size()==1) {
        const int next=branches.front().first;const auto& node=grid.nodes[next];
        plan.target=next;plan.moveLevels=1;
        const bool past=std::find(choices.walkPast.begin(),choices.walkPast.end(),next)!=choices.walkPast.end();
        if(g.needs(next) && !past) {
            if(!sphereAdvanceStandard(node.sphere)) {plan.kind=AdvanceKind::StopRare;plan.sphere=node.sphere;return plan;}
            if(!have(stock,node.sphere)) {plan.kind=AdvanceKind::StopMissing;plan.sphere=node.sphere;return plan;}
            plan.activate=next;plan.sphere=node.sphere;
        }
        plan.kind=levels>=plan.moveLevels?AdvanceKind::Step:AdvanceKind::StopLevels;
        return plan;
    }
    // Nothing open here: walk back over travelled links to the nearest node
    // that still has a worthwhile branch, as one Move.
    std::vector<int> parent(grid.nodes.size(),-2);std::queue<int> pending;pending.push(g.at);parent[g.at]=-1;
    while(!pending.empty()) {
        const int u=pending.front();pending.pop();
        if(u!=g.at) for(const auto& [next,link]:g.adjacent[u]) {
            (void)link;if(!g.valid(next) || grid.nodes[next].locked || g.visited(next)) continue;
            if(worthwhile(measure(g,u,next,stock))) {
                for(int v=u;v>=0;v=parent[v]) plan.route.push_back(v);
                std::reverse(plan.route.begin(),plan.route.end());
                plan.kind=AdvanceKind::Return;plan.target=u;
                plan.moveLevels=(static_cast<unsigned>(plan.route.size()-1)+3)/4;
                if(levels<plan.moveLevels) plan.kind=AdvanceKind::StopLevels;
                return plan;
            }
        }
        for(const auto& [next,link]:g.adjacent[u]) if(parent[next]==-2 && g.travelled(link) && g.valid(next)) {parent[next]=u;pending.push(next);}
    }
    plan.kind=plan.passedLocks.empty()?AdvanceKind::StopEnd:AdvanceKind::StopLocked;
    return plan;
}
bool sphereAdvanceApply(GridSnapshot& grid,SphereStock& stock,const AdvancePlan& plan) {
    if(grid.character<0 || grid.character>=7) return false;
    const unsigned bit=1u<<grid.character;
    auto activate=[&] {
        if(plan.activate<0) return;
        grid.nodes[plan.activate].activated|=bit;auto& count=stock[plan.sphere];if(count) --count;
    };
    switch(plan.kind) {
    case AdvanceKind::ActivateHere:case AdvanceKind::ActivateTip:activate();return true;
    case AdvanceKind::Step:
        activate();
        for(auto& link:grid.links) if((link.a==plan.at && link.b==plan.target) || (link.b==plan.at && link.a==plan.target)) link.travelled|=bit;
        grid.positions[grid.character]=plan.target;grid.levels[grid.character]-=plan.moveLevels;return true;
    case AdvanceKind::Return:
        grid.positions[grid.character]=plan.target;grid.levels[grid.character]-=plan.moveLevels;return true;
    default:return false;
    }
}
#ifndef FFX_ADVANCE_CORE_ONLY
namespace {
std::wstring count(unsigned n,const wchar_t* one,const wchar_t* many) {return std::to_wstring(n)+L" "+(n==1?one:many);}
std::wstring spheresText(const std::map<unsigned,unsigned>& spheres) {
    std::vector<std::wstring> parts;
    for(const auto& [id,n]:spheres) parts.push_back(std::to_wstring(n)+L" "+sphereItemLabel(id));
    return join(parts,L", ");
}
// "up to Esuna, node 337" when one arrow selects it; otherwise just the node,
// without the cursor hint that names F6.
std::wstring way(const GridSnapshot& grid,int from,int to) {
    auto text=sphereNextText(grid,GridRoute{{from,to}});
    if(text.empty() || text.find(L"F6")!=std::wstring::npos || text.find(L"No direct")!=std::wstring::npos) return L"to "+sphereNodeLabel(grid,to);
    return text;
}
std::wstring branchText(const GridSnapshot& grid,const AdvanceBranch& b,int fork,size_t index) {
    std::wstring text=L"Branch "+std::to_wstring(index+1)+L", "+way(grid,fork,b.first)+L": ";
    if(b.continuesPath) {
        text+=b.shape==AdvanceShape::Long?L"main path, "+std::to_wstring(BranchCap)+L" or more nodes":L"main path, "+count(b.nodes,L"node",L"nodes");
    } else if(b.shape==AdvanceShape::Long) {
        text+=std::to_wstring(BranchCap)+L" or more nodes";
    } else {
        text+=count(b.nodes,L"node",L"nodes")+L", ";
        text+=b.shape==AdvanceShape::DeadEnd?L"dead end":b.shape==AdvanceShape::EndsAtLock?L"ends at "+sphereNodeLabel(grid,b.lock):L"rejoins at "+sphereNodeLabel(grid,b.rejoin);
    }
    if(b.continuesPath) return text;
    if(!b.spheres.empty()) text+=(b.shape==AdvanceShape::Long?L", the first of them need ":L", needs ")+spheresText(b.spheres);
    if(!b.abilities.empty()) {
        std::vector<std::wstring> names;for(int a:b.abilities) names.push_back(grid.nodes[a].name);
        text+=(names.size()==1?L", ability ":L", abilities ")+join(names,L", ");
    }
    if(b.levels && b.shape!=AdvanceShape::Long) text+=L", "+count(b.levels,L"Sphere Level",L"Sphere Levels")+L" there and back";
    if(!b.affordable) text+=L", not enough spheres for all of it";
    if(b.rare) text+=L", includes a node that needs a rare sphere";
    return text;
}
std::wstring planText(const GridSnapshot& grid,const AdvancePlan& plan) {
    const auto label=[&](int n){return sphereNodeLabel(grid,n);};
    switch(plan.kind) {
    case AdvanceKind::ActivateHere:return L"Use "+sphereItemLabel(plan.sphere)+L" on "+label(plan.target)+L", where you stand";
    case AdvanceKind::ActivateTip:return L"Use "+sphereItemLabel(plan.sphere)+L" on "+label(plan.target)+L", "+way(grid,plan.at,plan.target)+L", without moving. It is a one-node dead end";
    case AdvanceKind::Step:return (plan.activate>=0?L"Use "+sphereItemLabel(plan.sphere)+L" on the next node, then move ":L"Move ")+way(grid,plan.at,plan.target)+L", 1 Sphere Level";
    case AdvanceKind::Return:return L"Branch finished. Walk back to "+label(plan.target)+L" in one Move, "+count(plan.moveLevels,L"Sphere Level",L"Sphere Levels");
    case AdvanceKind::Fork:return sphereAdvanceForkText(grid,plan);
    case AdvanceKind::AskKey:return L"Stop at "+label(plan.target)+L". You have "+std::to_wstring(sphereStock(plan.sphere))+L" "+sphereItemLabel(plan.sphere)+L". Auto-advance will ask whether to use it";
    case AdvanceKind::StopMissing:return L"Stop. "+label(plan.target)+L" needs a "+sphereItemLabel(plan.sphere)+L" and you have none";
    case AdvanceKind::StopRare:return L"Stop. "+label(plan.target)+L" needs a "+sphereItemLabel(plan.sphere)+L". Auto-advance leaves rare spheres to you";
    case AdvanceKind::StopLevels:
        if(plan.activate>=0) return L"Use "+sphereItemLabel(plan.sphere)+L" on "+label(plan.activate)+L", then stop: no Sphere Levels to move there";
        return L"Stop. No Sphere Levels to move"+(plan.target>=0?L". Next is "+label(plan.target):std::wstring{});
    case AdvanceKind::StopLocked:return L"Stop. The only way on is locked and you have no key";
    case AdvanceKind::StopEnd:return L"Stop. Nothing left to activate from here";
    default:return L"Auto-advance cannot read this grid";
    }
}
}
std::wstring sphereAdvanceForkText(const GridSnapshot& grid,const AdvancePlan& plan) {
    std::vector<std::wstring> parts{L"Fork at "+sphereNodeLabel(grid,plan.target)};
    for(size_t i=0;i<plan.branches.size();++i) parts.push_back(branchText(grid,plan.branches[i],plan.target,i));
    if(!plan.branches.empty()) parts.push_back(L"Recommended: branch 1");
    return join(parts,L". ");
}
std::wstring sphereAdvancePreviewText(const GridSnapshot& start,const SphereStock& startStock) {
    if(start.character<0 || start.character>=7) return L"Auto-advance cannot read this grid.";
    auto grid=start;auto stock=startStock;
    const auto first=sphereAdvancePlan(grid,stock);
    std::vector<std::wstring> parts{L"Auto-advance preview, "+spherePlayerLabel(grid.character)+L", "+count(grid.levels[grid.character],L"Sphere Level",L"Sphere Levels")};
    std::vector<std::wstring> held;
    for(unsigned id:{PowerSphere,ManaSphere,SpeedSphere,AbilitySphere}) held.push_back(std::to_wstring(have(stock,id))+L" "+sphereItemLabel(id));
    parts.back()+=L", "+join(held,L", ");
    for(int lock:first.passedLocks) parts.push_back(L"Passing "+sphereNodeLabel(grid,lock)+L", no key");
    for(int tip:first.leftRare) parts.push_back(sphereNodeLabel(grid,tip)+L" is left for a "+sphereItemLabel(grid.nodes[tip].sphere));
    for(int tip:first.leftMissing) parts.push_back(sphereNodeLabel(grid,tip)+L" skipped, no "+sphereItemLabel(grid.nodes[tip].sphere));
    parts.push_back(L"Next: "+planText(grid,first));
    // Look ahead: what Shift+F would do before it needs you.
    unsigned activated=0,moves=0,spent=0;std::map<unsigned,unsigned> used;
    AdvancePlan plan=first;
    for(unsigned guard=0;guard<400 && sphereAdvanceApply(grid,stock,plan);++guard) {
        if(plan.activate>=0) {++activated;++used[plan.sphere];}
        if(plan.kind==AdvanceKind::Step || plan.kind==AdvanceKind::Return) {++moves;spent+=plan.moveLevels;}
        plan=sphereAdvancePlan(grid,stock);
    }
    if(plan.kind!=first.kind || activated || moves) {
        std::wstring run=L"Shift+F would activate "+count(activated,L"node",L"nodes");
        if(!used.empty()) run+=L" using "+spheresText(used);
        if(moves) run+=L", make "+count(moves,L"move",L"moves")+L" for "+count(spent,L"Sphere Level",L"Sphere Levels");
        run+=L", then: "+planText(grid,plan);
        parts.push_back(run);
    }
    return join(parts,L". ")+L".";
}
namespace {
// Preparation-owner state for F / Shift+F. choiceCount is the only part the
// game thread reads (to enable the 1 to 4 keys).
struct Session {
    enum class Prompt {None,Fork,Key};
    unsigned epoch=0;int character=-1;
    AdvanceChoices choices;
    Prompt prompt=Prompt::None;int at=-1;std::vector<int> options;unsigned key=0;
    bool run=false;
    std::vector<int> announcedLocks;
} session;
std::atomic<unsigned> choiceCount{0};
void clearPrompt() {session.prompt=Session::Prompt::None;session.options.clear();choiceCount.store(0,std::memory_order_release);}
std::wstring notices(const GridSnapshot& grid,const AdvancePlan& plan) {
    std::vector<std::wstring> parts;
    for(int lock:plan.passedLocks) {
        auto& said=session.announcedLocks;
        if(std::find(said.begin(),said.end(),lock)!=said.end()) continue;
        said.push_back(lock);parts.push_back(L"Passing "+sphereNodeLabel(grid,lock)+L", no key");
    }
    for(int tip:plan.leftRare) parts.push_back(sphereNodeLabel(grid,tip)+L" is left for a "+sphereItemLabel(grid.nodes[tip].sphere));
    for(int tip:plan.leftMissing) parts.push_back(sphereNodeLabel(grid,tip)+L" skipped, no "+sphereItemLabel(grid.nodes[tip].sphere));
    return parts.empty()?std::wstring{}:join(parts,L". ")+L". ";
}
}
unsigned sphereAdvanceChoices() {return choiceCount.load(std::memory_order_acquire);}
// key: 0 F, 1 Ctrl+F preview, 2 Shift+F continuation (queued by the driver),
// 10 to 13 the answer 1 to 4 to an open fork or key question.
void sphereAdvanceKey(bool shift,unsigned key) {
    if(nativeGameThread() && key!=1 && key!=2 && sphereDriveBusy()) {
        sphereDriveCancel();output(L"Auto-advance stopping.",true,"sphere-advance");return;
    }
    if(queueSphereWork(SphereWork::Advance,shift,key)) return;
    GridSnapshot grid;
    if(!sphereSnapshot(grid)) {sphereEmit(L"Open the Sphere Grid for auto-advance.",true,"sphere-advance");return;}
    const auto stock=sphereAdvanceStock(grid);
    if(key==1) {sphereEmit(sphereAdvancePreviewText(grid,stock),true,"sphere-advance");return;}
    auto& s=session;
    if(s.epoch!=generation() || s.character!=grid.character) {clearPrompt();s=Session{};s.epoch=generation();s.character=grid.character;}
    const int at=grid.character>=0 && grid.character<7?grid.positions[grid.character]:-1;
    if(key>=10) {
        const unsigned n=key-10;
        if(s.prompt==Session::Prompt::None || s.at!=at) {clearPrompt();sphereEmit(L"No auto-advance question is open. Press F.",true,"sphere-advance");return;}
        if(n>=s.options.size()) {sphereEmit(L"Press 1 to "+std::to_wstring(s.options.size())+L".",true,"sphere-advance");return;}
        if(s.prompt==Session::Prompt::Fork) {s.choices.forkAt=s.at;s.choices.chosen=s.options[n];}
        else if(n==0) {
            const int lock=s.options.front();const unsigned sphere=s.key;clearPrompt();
            SphereDriveJob job;job.epoch=generation();job.character=grid.character;job.at=at;job.useNode=lock;job.sphere=sphere;job.run=s.run;
            if(!sphereDriveStart(job)) {sphereEmit(L"Auto-advance is busy. Press F again.",true,"sphere-advance");return;}
            sphereEmit(L"Using "+sphereItemLabel(sphere)+L" on "+sphereNodeLabel(grid,lock)+L".",true,"sphere-advance");
            return;
        }
        else s.choices.declinedLocks.push_back(s.options.front());
        shift=s.run;clearPrompt();
    } else if(key==0) {s.run=shift;clearPrompt();}
    else if(!s.run) return;
    const auto plan=sphereAdvancePlan(grid,stock,s.choices);
    const auto prefix=notices(grid,plan);
    switch(plan.kind) {
    case AdvanceKind::Fork: {
        s.prompt=Session::Prompt::Fork;s.at=plan.at;s.options.clear();
        for(const auto& b:plan.branches) if(s.options.size()<4) s.options.push_back(b.first);
        choiceCount.store(static_cast<unsigned>(s.options.size()),std::memory_order_release);
        sphereEmit(prefix+sphereAdvanceForkText(grid,plan)+L". Press 1 to "+std::to_wstring(s.options.size())+L" to choose a branch.",true,"sphere-advance");
        return;
    }
    case AdvanceKind::AskKey:
        s.prompt=Session::Prompt::Key;s.at=plan.at;s.options={plan.target};s.key=plan.sphere;choiceCount.store(2,std::memory_order_release);
        sphereEmit(prefix+sphereNodeLabel(grid,plan.target)+L" is next to you. You have "+std::to_wstring(sphereStock(plan.sphere))+L" "+sphereItemLabel(plan.sphere)+
            L". Press 1 to use one and open it, or 2 to leave it locked.",true,"sphere-advance");
        return;
    case AdvanceKind::StopRare:case AdvanceKind::StopMissing:
        s.run=false;
        if(plan.target!=plan.at) {
            s.choices.walkPast.push_back(plan.target);
            sphereEmit(prefix+planText(grid,plan)+L". Press F to walk past it without activating it.",true,"sphere-advance");
        } else sphereEmit(prefix+planText(grid,plan)+L".",true,"sphere-advance");
        return;
    case AdvanceKind::StopLevels:
        if(plan.activate<0) {s.run=false;sphereEmit(prefix+planText(grid,plan)+L".",true,"sphere-advance");return;}
        [[fallthrough]]; // activation needs no Sphere Levels: activate, then stop
    case AdvanceKind::ActivateHere:case AdvanceKind::ActivateTip:case AdvanceKind::Step:case AdvanceKind::Return: {
        SphereDriveJob job;job.epoch=generation();job.character=grid.character;job.at=plan.at;job.run=s.run;
        if(plan.kind==AdvanceKind::StopLevels) {s.run=false;job.run=false;}
        if(plan.kind==AdvanceKind::Return || plan.kind==AdvanceKind::Step) job.moveTo=plan.target;
        if(plan.activate>=0) {job.useNode=plan.activate;job.sphere=plan.sphere;}
        if(!sphereDriveStart(job)) {s.run=false;sphereEmit(L"Auto-advance is busy. Press F again.",true,"sphere-advance");return;}
        sphereEmit(prefix+planText(grid,plan)+L".",true,"sphere-advance");
        return;
    }
    default:
        s.run=false;sphereEmit(prefix+planText(grid,plan)+L".",true,"sphere-advance");
        return;
    }
}
#endif
}
