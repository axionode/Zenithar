// Planning: strategic plans across projects, project links with synergy goals, and the links map (ADR-0010).
#include <algorithm>
#include <cmath>
#include <map>

#include "app/app.h"
#include "core/graph.h"

namespace zn {

using namespace ui;
using namespace ui::theme;

namespace {

// ---------------------------------------------------------------- map state

struct MapState {
    int rev = -1;
    std::map<i64, std::pair<double, double>> pos;   // virtual coordinates
    double panX = 0, panY = 0, zoom = 1;
    bool showUnlinked = false;
    i64 dragNode = 0;
    i64 linkFrom = 0;        // Alt+drag from a project draws a new link
    bool panning = false;
    float lastX = 0, lastY = 0;
    bool moved = false;
};
MapState M_;

std::vector<const Project*> mapProjects(App& a) {
    std::vector<const Project*> v;
    for (auto& p : a.st.projects) {
        if (p.deleted || p.status == ProjectStatus::Archived) continue;
        if (!M_.showUnlinked && a.st.connectionsOf(p.id).empty()) continue;
        v.push_back(&p);
    }
    return v;
}

void relayout(App& a, bool all) {
    auto ps = mapProjects(a);
    std::vector<GNode> nodes;
    std::map<i64, int> index;
    for (auto* p : ps) {
        GNode n;
        n.id = p->id;
        n.r = 34;
        if (!all && p->hasMap) { n.fixed = true; n.x = p->mapX; n.y = p->mapY; }
        else if (!all && M_.pos.count(p->id)) { n.fixed = true; n.x = M_.pos[p->id].first; n.y = M_.pos[p->id].second; }
        index[p->id] = (int)nodes.size();
        nodes.push_back(n);
    }
    std::vector<GEdge> edges;
    for (auto& cn : a.st.connections) {
        if (cn.deleted || cn.archived) continue;
        for (size_t i = 0; i < cn.projects.size(); ++i)
            for (size_t j = i + 1; j < cn.projects.size(); ++j)
                if (index.count(cn.projects[i]) && index.count(cn.projects[j]))
                    edges.push_back({index[cn.projects[i]], index[cn.projects[j]], 1.0});
    }
    bool anyFree = false;
    for (auto& n : nodes) anyFree |= !n.fixed;
    if (anyFree) graphLayout(nodes, edges, 400);
    M_.pos.clear();
    for (auto& n : nodes) M_.pos[n.id] = {n.x, n.y};
    if (all) for (auto& n : nodes) a.st.setProjectMap(n.id, 0, 0, false);
}

}  // namespace

void drawLinksMap(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    if (M_.rev != a.st.rev() && !M_.dragNode) { M_.rev = a.st.rev(); relayout(a, false); }
    g.fillRound(r, radiusM, night1);
    g.strokeRound(r, radiusM, hairline);
    auto ps = mapProjects(a);
    if (ps.empty()) {
        drawEmpty(a, r, Icon::Graph, tr(S::EmptyLinksTitle), tr(S::EmptyLinksHint));
        return;
    }
    c.pushClip(r);
    float cx = r.cx(), cy = r.cy();
    auto toScreen = [&](double x, double y) { return Pt{(float)(cx + (x + M_.panX) * M_.zoom), (float)(cy + (y + M_.panY) * M_.zoom)}; };
    // subtle dot grid
    float step = 32 * (float)M_.zoom;
    if (step > 12) {
        float ox = std::fmod((float)(cx + M_.panX * M_.zoom), step), oy = std::fmod((float)(cy + M_.panY * M_.zoom), step);
        for (float x = r.x + ox; x < r.r(); x += step)
            for (float y = r.y + oy; y < r.b(); y += step) g.circle(x, y, 0.8f, snow3.withAlpha(0.18f));
    }
    // connections: blobs around their projects, lines between members (ADR-0010)
    struct Label { Rect r; i64 id; };
    std::vector<Label> labels;
    for (auto& cn : a.st.connections) {
        if (cn.deleted || cn.archived) continue;
        std::vector<Pt> pts;
        std::vector<GPt> gp;
        for (i64 pid : cn.projects) {
            auto it = M_.pos.find(pid);
            if (it == M_.pos.end()) continue;
            Pt s = toScreen(it->second.first, it->second.second);
            pts.push_back(s);
            gp.push_back({s.x, s.y});
        }
        if (pts.size() < 2) continue;
        Color col = palette(cn.color);
        auto hull = convexHull(gp);
        std::vector<Pt> hp;
        for (auto& h : hull) hp.push_back({(float)h.x, (float)h.y});
        g.smoothBlob(hp, 46 * (float)M_.zoom, col.withAlpha(0.07f), col.withAlpha(0.35f));
        for (size_t i = 0; i < pts.size(); ++i)
            for (size_t j = i + 1; j < pts.size(); ++j) g.dashedLine(pts[i].x, pts[i].y, pts[j].x, pts[j].y, col.withAlpha(0.45f), 1.4f);
        float minY = 1e9f, sumX = 0;
        for (auto& p : pts) { minY = std::min(minY, p.y); sumX += p.x; }
        float lw = g.measure(cn.name, Font::Caption) + 28;
        Rect lr{sumX / pts.size() - lw / 2, minY - 46 * (float)M_.zoom - 26, lw, 24};
        labels.push_back({lr, cn.id});
        bool o = c.mouseOver(lr);
        g.fillRound(lr, 12, o ? mix(night3, col, 0.3f) : mix(night2, col, 0.18f));
        g.icon(Icon::Link, {lr.x + 8, lr.cy() - 6, 12, 12}, col, 1.5f);
        g.text(cn.name, {lr.x + 22, lr.y, lr.w - 26, lr.h}, Font::Caption, snow1);
    }
    // nodes
    float nr = std::clamp(26 * (float)M_.zoom, 14.0f, 40.0f);
    i64 hoverNode = 0;
    for (auto* p : ps) {
        auto it = M_.pos.find(p->id);
        if (it == M_.pos.end()) continue;
        Pt s = toScreen(it->second.first, it->second.second);
        Rect hit{s.x - nr, s.y - nr, nr * 2, nr * 2};
        bool o = c.mouseOver(hit);
        if (o) hoverNode = p->id;
        Color col = palette(p->color);
        float hv = c.anim(makeId(p->id, makeId("map-node")), o || M_.dragNode == p->id ? 1.0f : 0.0f, 20);
        g.circle(s.x, s.y, nr + 4 * hv, mix(night2, col, 0.25f + 0.15f * hv));
        g.ring(s.x, s.y, nr + 4 * hv, col, 1.6f);
        float is = nr * 0.9f;
        g.icon(p->icon, {s.x - is / 2, s.y - is / 2, is, is}, col, 1.7f);
        float tw = g.measure(p->name, Font::Caption) + 8;
        g.text(p->name, {s.x - tw / 2, s.y + nr + 6, tw, 18}, Font::Caption, snow1, Align::Center);
        if (p->personal) g.text(tr(S::PersonalShort), {s.x - 60, s.y + nr + 22, 120, 16}, Font::Tiny, snow3, Align::Center);
    }
    c.popClip();
    // interactions: drag nodes, pan the canvas, Ctrl+wheel zooms, Alt+drag links two projects (ADR-0010)
    bool overMap = c.mouseOver(r);
    if (overMap && c.in.wheel != 0) {
        if (c.in.ctrl) {
            double old = M_.zoom;
            M_.zoom = std::clamp(M_.zoom * (c.in.wheel > 0 ? 1.12 : 1 / 1.12), 0.4, 2.5);
            // keep the point under the cursor in place
            double vx = (c.in.mx - cx) / old - M_.panX, vy = (c.in.my - cy) / old - M_.panY;
            M_.panX = (c.in.mx - cx) / M_.zoom - vx;
            M_.panY = (c.in.my - cy) / M_.zoom - vy;
        } else {
            M_.panY += c.in.wheel / 120.0 * 60 / M_.zoom;
        }
        c.in.wheel = 0;
        c.repaint = true;
    }
    if (overMap && c.in.pressed && !c.in.dbl) {
        bool onLabel = false;
        for (auto& l : labels) if (l.r.contains(c.in.mx, c.in.my)) onLabel = true;
        if (hoverNode && c.in.alt) M_.linkFrom = hoverNode;
        else if (hoverNode) M_.dragNode = hoverNode;
        else if (!onLabel) M_.panning = true;
        M_.lastX = c.in.mx;
        M_.lastY = c.in.my;
        M_.moved = false;
        c.active = makeId("map");
    }
    if (M_.linkFrom && c.in.down) {
        auto it = M_.pos.find(M_.linkFrom);
        if (it != M_.pos.end()) {
            Pt s = toScreen(it->second.first, it->second.second);
            g.dashedLine(s.x, s.y, c.in.mx, c.in.my, look.accent, 2);
            g.circle(c.in.mx, c.in.my, 4, look.accent);
        }
        c.cursor = Cursor::Hand;
        c.repaint = true;
    }
    if (c.in.down && (M_.dragNode || M_.panning)) {
        float dx = c.in.mx - M_.lastX, dy = c.in.my - M_.lastY;
        if (std::fabs(dx) + std::fabs(dy) > 0) {
            if (M_.dragNode) { M_.pos[M_.dragNode].first += dx / M_.zoom; M_.pos[M_.dragNode].second += dy / M_.zoom; }
            else { M_.panX += dx / M_.zoom; M_.panY += dy / M_.zoom; }
            M_.lastX = c.in.mx;
            M_.lastY = c.in.my;
            M_.moved = true;
            c.repaint = true;
        }
        c.cursor = Cursor::SizeAll;
    }
    if (c.in.released && M_.linkFrom) {
        if (hoverNode && hoverNode != M_.linkFrom) a.showDialog(makeConnectionDialog(a, nullptr, M_.linkFrom, hoverNode));
        M_.linkFrom = 0;
    }
    if (c.in.released && (M_.dragNode || M_.panning)) {
        if (M_.dragNode && M_.moved) {
            auto& pp = M_.pos[M_.dragNode];
            a.st.setProjectMap(M_.dragNode, pp.first, pp.second, true);
        } else if (M_.dragNode && !M_.moved) {
            a.openProject(M_.dragNode);
        }
        M_.dragNode = 0;
        M_.panning = false;
    }
    for (auto& l : labels) {
        bool o = c.mouseOver(l.r);
        if (o) c.cursor = Cursor::Hand;
        if (o && c.clicked(makeId(l.id, makeId("map-label")), l.r, true)) a.openConnection(l.id);
    }
    if (hoverNode && !M_.dragNode) c.cursor = Cursor::Hand;
    g.text(tr(S::MapHint), {r.x + 14, r.b() - 28, r.w - 28, 20}, Font::Tiny, snow3);
}

// ---------------------------------------------------------------- planning page

void drawPlanningPage(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    const float pad = 28;
    Rect hdr{r.x + pad, r.y + 18, r.w - 2 * pad, 36};
    pageHeader(a, hdr, tr(S::NavPlanning));
    int& tab = a.nav.tab;
    std::vector<std::wstring> tabs{tr(S::TabPlans), tr(S::TabLinks), tr(S::TabMap)};
    float tw = 360;
    Rect tr2{hdr.x + g.measure(tr(S::NavPlanning), Font::Title) + 30, hdr.y + 2, tw, 32};
    int nt = segmented(c, makeId("pl-tabs"), tr2, tabs, tab, look.accent);
    if (nt != tab) tab = nt;
    float bw = buttonWidth(c, tr(S::LinkNew), Icon::Link);
    if (button(c, makeId("pl-newlink"), {hdr.r() - bw, hdr.y, bw, 36}, tr(S::LinkNew), tab == 0 ? Btn::Secondary : Btn::Primary, Icon::Link))
        a.showDialog(makeConnectionDialog(a, nullptr, 0));
    Rect body{r.x + pad, hdr.b() + 20, r.w - 2 * pad, r.b() - hdr.b() - 28};
    if (tab == 0) {
        // all strategic plans by horizon (ADR-0010)
        static int rev = -1;
        struct Entry { PlanItem item; i64 project; i64 conn; };
        static std::vector<Entry> entries;
        if (rev != a.st.rev()) {
            rev = a.st.rev();
            entries.clear();
            for (auto& p : a.st.projects) {
                if (p.deleted || p.status == ProjectStatus::Archived) continue;
                for (auto& it : a.st.planItems(p.id, 0)) if (!it.parentId) entries.push_back({it, p.id, 0});
            }
            for (auto& cn : a.st.connections) {
                if (cn.deleted) continue;
                for (auto& it : a.st.planItems(0, cn.id)) if (!it.parentId) entries.push_back({it, 0, cn.id});
            }
        }
        if (entries.empty()) {
            drawEmpty(a, body, Icon::Plan, tr(S::PlanEmpty), tr(S::NavProjects));
            return;
        }
        Horizon order[] = {Horizon::Month, Horizon::Quarter, Horizon::Year, Horizon::Someday, Horizon::None};
        int cols = body.w > 1200 ? 5 : body.w > 900 ? 3 : body.w > 600 ? 2 : 1;
        float gap = 14, cw = (body.w - gap * (cols - 1)) / cols;
        static float h = 600;
        float off = c.scrollBegin(makeId("pl-plans"), {body.x - 4, body.y, body.w + 8, body.h}, h);
        std::vector<float> colY(cols, body.y - off);
        int ci = 0;
        float maxY = 0;
        for (Horizon hz : order) {
            std::vector<const Entry*> list;
            for (auto& e : entries) if (e.item.horizon == hz) list.push_back(&e);
            if (list.empty()) continue;
            float x = body.x + ci * (cw + gap), y = colY[ci];
            float ch = 48 + list.size() * 50.0f;
            card(c, {x, y, cw, ch}, night2);
            sectionLabel(c, {x + 16, y + 14, cw - 32, 20}, horizonName(hz) + L" · " + std::to_wstring(list.size()));
            float yy = y + 42;
            for (auto* e : list) {
                Rect row{x + 8, yy, cw - 16, 46};
                bool o = c.mouseOver(row);
                if (o) g.fillRound(row, 8, night3);
                g.circle(row.x + 14, row.y + 14, 4.5f, planStatusColor(e->item.status));
                g.text(e->item.title, {row.x + 28, row.y + 4, row.w - 36, 20}, Font::Small,
                       e->item.status >= PlanStatus::Done ? snow3 : snow1);
                std::wstring where;
                Color wc = snow3;
                if (e->project) { where = a.st.projectName(e->project); wc = a.projectColor(e->project); }
                else if (auto cn = a.st.connection(e->conn)) { where = cn->name; wc = palette(cn->color); }
                g.circle(row.x + 31, row.y + 33, 3, wc);
                std::wstring meta = where;
                if (e->item.target.set()) meta += L" · " + dateShort(e->item.target);
                if (e->item.tasksTotal) meta += L" · " + std::to_wstring(e->item.tasksDone) + L"/" + std::to_wstring(e->item.tasksTotal);
                g.text(meta, {row.x + 40, row.y + 24, row.w - 48, 18}, Font::Tiny, snow3);
                if (o) c.cursor = Cursor::Hand;
                if (o && c.clicked(makeId(e->item.id, makeId("pl-item")), row, true)) {
                    if (e->project) a.openProject(e->project, 2);
                    else a.openConnection(e->conn);
                }
                yy += 50;
            }
            colY[ci] = y + ch + gap;
            maxY = std::max(maxY, colY[ci]);
            ci = (int)(std::min_element(colY.begin(), colY.end()) - colY.begin());
        }
        float nh = maxY - (body.y - off) + 20;
        if (std::fabs(nh - h) > 1) { h = nh; c.repaint = true; }
        c.scrollEnd();
    } else if (tab == 1) {
        std::vector<const Connection*> list;
        for (auto& cn : a.st.connections) if (!cn.deleted) list.push_back(&cn);
        if (list.empty()) {
            drawEmpty(a, body, Icon::Link, tr(S::EmptyLinksTitle), tr(S::EmptyLinksHint));
            return;
        }
        int cols = std::max(1, (int)((body.w + 14) / (360 + 14)));
        float gap = 14, cw = (body.w - gap * (cols - 1)) / cols, ch = 170;
        int rows = ((int)list.size() + cols - 1) / cols;
        float off = c.scrollBegin(makeId("pl-links"), {body.x - 4, body.y, body.w + 8, body.h}, rows * (ch + gap) + 20);
        for (size_t i = 0; i < list.size(); ++i) {
            const Connection& cn = *list[i];
            Rect cr{body.x + (i % cols) * (cw + gap), body.y + (i / cols) * (ch + gap) - off, cw, ch};
            if (cr.b() < body.y || cr.y > body.b()) continue;
            bool o = c.mouseOver(cr);
            Color col = palette(cn.color);
            g.fillRound(cr, radiusM, o ? night3 : night2);
            g.strokeRound(cr, radiusM, hairline);
            iconBadge(c, {cr.x + 16, cr.y + 16, 36, 36}, Icon::Link, col, 0.5f);
            g.text(cn.name, {cr.x + 62, cr.y + 16, cr.w - 78, 22}, Font::Subtitle, cn.archived ? snow3 : snow1);
            g.text(countOf((long long)cn.projects.size(), S::ProjectOne, S::ProjectFew, S::ProjectMany), {cr.x + 62, cr.y + 38, cr.w - 78, 18}, Font::Caption, snow3);
            if (!cn.description.empty()) {
                c.pushClip({cr.x + 16, cr.y + 62, cr.w - 32, 40});
                g.textWrapped(cn.description, {cr.x + 16, cr.y + 62, cr.w - 32, 40}, Font::Small, snow2);
                c.popClip();
            }
            float px = cr.x + 16, py = cr.b() - 40;
            for (i64 pid : cn.projects) {
                std::wstring pn = a.st.projectName(pid);
                float pw = chipWidth(c, pn);
                if (px + pw > cr.r() - 16) break;
                if (chip(c, makeId(pid, makeId(cn.id, makeId("pl-lp"))), {px, py, pw, 24}, pn, a.projectColor(pid)) == 1) a.openProject(pid);
                px += pw + 6;
            }
            if (o) c.cursor = Cursor::Hand;
            if (o && c.clicked(makeId(cn.id, makeId("pl-link")), cr, true)) a.openConnection(cn.id);
        }
        c.scrollEnd();
    } else {
        Rect mr = body;
        float y = body.y - 4;
        bool su = M_.showUnlinked;
        float cw = g.measure(tr(S::ShowUnlinked), Font::Body) + 30;
        if (checkbox(c, makeId("pl-unlinked"), {body.x, y, cw, 30}, su, tr(S::ShowUnlinked), look.accent)) { M_.showUnlinked = su; M_.rev = -1; }
        float rw = buttonWidth(c, tr(S::Relayout), Icon::Sparkle);
        if (button(c, makeId("pl-relayout"), {body.x + cw + 16, y, rw, 30}, tr(S::Relayout), Btn::Ghost, Icon::Sparkle)) {
            relayout(a, true);
            M_.panX = M_.panY = 0;
            M_.zoom = 1;
        }
        mr.y += 36;
        mr.h -= 36;
        drawLinksMap(a, mr);
    }
}

// ---------------------------------------------------------------- connection page

void drawConnectionPage(App& a, const Rect& r) {
    auto& c = a.ctx;
    auto& g = a.gfx;
    const Connection* cp = a.st.connection(a.nav.id);
    if (!cp || cp->deleted) { drawEmpty(a, r, Icon::Link, tr(S::ErrNotFound), L""); return; }
    Connection cn = *cp;
    const float pad = 28;
    Color col = palette(cn.color);
    Rect hdr{r.x + pad, r.y + 18, r.w - 2 * pad, 56};
    iconBadge(c, {hdr.x, hdr.y, 52, 52}, Icon::Link, col, 0.46f);
    g.text(cn.name, {hdr.x + 66, hdr.y + 2, hdr.w - 300, 30}, Font::Title, snow1);
    g.text(std::wstring(tr(S::LinkLabel)) + L" · " + countOf((long long)cn.projects.size(), S::ProjectOne, S::ProjectFew, S::ProjectMany),
           {hdr.x + 66, hdr.y + 34, hdr.w - 300, 20}, Font::Small, snow3);
    float bx = hdr.r();
    if (iconButton(c, makeId("cn-menu"), {bx - 34, hdr.y + 2, 32, 32}, Icon::Dots, snow2, false, 18)) {
        std::vector<MenuItem> m{{tr(S::Edit), 1, Icon::Pencil}, {cn.archived ? tr(S::Unarchive) : tr(S::Archive), 2, Icon::Archive}, MenuItem::sep(),
                                {tr(S::Delete), 3, Icon::Trash, red}};
        c.openMenu(makeId("cn-menu-m"), bx - 34, hdr.y + 36, std::move(m));
    }
    int cmd = 0;
    if (c.takeMenuResult(makeId("cn-menu-m"), cmd)) {
        if (cmd == 1) a.showDialog(makeConnectionDialog(a, cp, 0));
        else if (cmd == 2) { Connection after = cn; after.archived = !cn.archived; a.st.saveConnection(cn, after); }
        else if (cmd == 3) {
            i64 id = cn.id;
            a.showDialog(makeConfirmDialog(tr(S::ConfirmDelete), cn.name, tr(S::Delete), [id](App& app) {
                app.st.deleteConnection(id);
                app.goBack();
            }));
        }
    }
    bx -= 42;
    float ew = buttonWidth(c, tr(S::Edit), Icon::Pencil);
    if (button(c, makeId("cn-edit"), {bx - ew, hdr.y + 2, ew, 34}, tr(S::Edit), Btn::Secondary, Icon::Pencil)) a.showDialog(makeConnectionDialog(a, cp, 0));
    Rect body{r.x + pad, hdr.b() + 18, r.w - 2 * pad, r.b() - hdr.b() - 24};
    static float h = 600;
    float off = c.scrollBegin(makeId("cn-scroll"), {body.x - 8, body.y, body.w + 16, body.h}, h);
    float y = body.y - off, y0 = y;
    bool two = body.w > 980;
    float mw = two ? body.w - 360 : body.w;
    if (!cn.description.empty()) {
        y += drawMarkdown(c, makeId("cn-desc"), {body.x, y, mw, 0}, cn.description, snow1) + 18;
    }
    // projects in the link
    sectionLabel(c, {body.x, y, mw, 20}, tr(S::NavProjects));
    y += 28;
    float px = body.x;
    for (i64 pid : cn.projects) {
        const Project* p = a.st.project(pid);
        if (!p) continue;
        Rect pr{px, y, std::min(260.0f, mw), 64};
        if (px + pr.w > body.x + mw) { px = body.x; y += 72; pr.x = px; pr.y = y; }
        bool o = c.mouseOver(pr);
        g.fillRound(pr, 10, o ? night3 : night2);
        g.strokeRound(pr, 10, hairline);
        iconBadge(c, {pr.x + 12, pr.y + 14, 36, 36}, p->icon, palette(p->color), 0.5f);
        g.text(p->name, {pr.x + 58, pr.y + 12, pr.w - 66, 20}, Font::BodyStrong, snow1);
        ProjectStats s = a.st.projectStats(pid, a.today);
        g.text(std::to_wstring(s.done) + L"/" + std::to_wstring(s.total) + (s.overdue ? L" · " + std::wstring(tr(S::OverdueShort)) + L" " + std::to_wstring(s.overdue) : L""),
               {pr.x + 58, pr.y + 34, pr.w - 66, 18}, Font::Caption, s.overdue ? overdue : snow3);
        if (o) c.cursor = Cursor::Hand;
        if (o && c.clicked(makeId(pid, makeId("cn-p")), pr, true)) a.openProject(pid);
        px += pr.w + 10;
    }
    y += 84;
    // synergy goals = the link's own strategic plan
    sectionLabel(c, {body.x, y, mw, 20}, tr(S::Synergies));
    y += 28;
    y += drawPlanList(a, {body.x + 8, y + off, mw - 8, 0}, 0, cn.id, off);
    // journal for the link
    float ly = two ? body.y - off : y + 20, lx = two ? body.r() - 330 : body.x, lw = two ? 330 : mw;
    sectionLabel(c, {lx, ly, lw, 20}, tr(S::History));
    ly += 28;
    ActivityQuery q;
    q.connectionId = cn.id;
    q.limit = 40;
    auto acts = a.st.activities(q);
    if (acts.empty()) { g.text(tr(S::JournalEmpty), {lx, ly, lw, 20}, Font::Small, snow3); ly += 28; }
    for (auto& x : acts) {
        std::wstring text = activityLine(a, x);
        float th = g.wrappedHeight(text, Font::Caption, lw);
        g.text(dateShort(x.localDate), {lx, ly, lw, 16}, Font::Tiny, snow3);
        g.textWrapped(text, {lx, ly + 16, lw, th + 2}, Font::Caption, snow2);
        ly += th + 24;
    }
    float nh = std::max(y, ly) - y0 + 40;
    if (std::fabs(nh - h) > 1) { h = nh; c.repaint = true; }
    c.scrollEnd();
}

}  // namespace zn
