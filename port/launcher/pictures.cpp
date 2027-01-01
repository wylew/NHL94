// pictures.cpp: gets the PWHL's logos and photos for this computer's own copy of the game. The launcher runs it: pictures <roster folder>
// Android does the same in Pictures.java. Photos come from the league's statistics service, or from Wikipedia, and every face comes out
// the same size (faces.cpp). It tells how it's going in lines the launcher reads. Downloads go through curl, which nearly every Linux has.
#include "faces.h"
#include "roster_source.h"          // made by player/CMakeLists.txt from leagues/pwhl/roster_source.csv
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <mutex>
#include <spawn.h>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_MAX_DIMENSIONS 8192
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "../third_party/stb_image.h"
#include "../third_party/stb_image_write.h"
#pragma GCC diagnostic pop
extern char **environ;
using std::string;

static string s_assets = "https://assets.leaguestat.com/pwhl",
    s_media = "https://lscluster.hockeytech.com/feed/index.php?feed=modulekit&key=446521baf8c38984&client_code=pwhl&fmt=json&view=player&category=media&player_id=",
    s_wikipedia = "https://en.wikipedia.org/w/api.php?action=query&format=json&redirects=1&prop=pageimages%7Cextracts&piprop=original&exintro=1&explaintext=1&titles=",
    s_badge = "https://res.cloudinary.com/pwhl-low/image/upload/c_fit,h_600,w_600/f_png/PWHL_Logo_Lockup_White_z8mr75";
static std::atomic<int> s_answers { 0 }, s_done { 0 }, s_found { 0 };
static bool s_no_curl;

// ---- just enough JSON ----
struct Json {
    string text; std::vector<Json> list; std::map<string, Json> named;        // numbers, true and the like are kept as text
    const Json &operator[](const char *k) const { static const Json none; auto i = named.find(k); return i == named.end() ? none : i->second; }
};
struct Reader {
    const string &s; size_t at = 0; int deep = 0;
    void space() { while (at < s.size() && strchr(" \t\r\n", s[at])) at++; }
    bool take(char c) { space(); if (at < s.size() && s[at] == c) { at++; return true; } return false; }
    string quoted()
    {
        string out;
        while (at < s.size() && s[at] != '"') {
            char c = s[at++];
            if (c != '\\' || at >= s.size()) { out += c; continue; }
            c = s[at++];
            if (c == 'u') {
                unsigned v = (unsigned)strtoul(s.substr(at, 4).c_str(), nullptr, 16); at = std::min(at + 4, s.size());
                if (v < 0x80) out += (char)v; else if (v < 0x800) { out += (char)(0xC0 | v >> 6); out += (char)(0x80 | (v & 63)); }
                else { out += (char)(0xE0 | v >> 12); out += (char)(0x80 | (v >> 6 & 63)); out += (char)(0x80 | (v & 63)); }
            } else out += c == 'n' ? '\n' : c == 't' ? '\t' : c;
        }
        at++; return out;
    }
    Json value()
    {
        Json j; space();
        if (++deep > 60) { at = s.size(); return j; }
        if (take('"')) j.text = quoted();
        else if (take('{')) { while (at < s.size() && !take('}')) { if (!take('"')) { at++; continue; } string k = quoted(); take(':'); j.named[k] = value(); take(','); } }
        else if (take('[')) { while (at < s.size() && !take(']')) { size_t was = at; j.list.push_back(value()); take(','); if (at == was) at++; } }
        else while (at < s.size() && !strchr(",]} \t\r\n", s[at])) j.text += s[at++];
        deep--; return j;
    }
};
static Json parse(const string &s) { Reader r { s }; return r.value(); }

// ---- files and addresses ----
static string fetch(const string &address)
{
    int fd[2]; if (pipe2(fd, O_CLOEXEC)) return "";
    const char *const args[] = { "curl", "-sfL", "--retry", "2", "--connect-timeout", "15", "--max-time", "90", "--max-filesize", "33554432",
        "-A", "NHL94/1 (https://github.com/wylew/NHL94)", "--", address.c_str(), nullptr };
    posix_spawn_file_actions_t to; posix_spawn_file_actions_init(&to); posix_spawn_file_actions_adddup2(&to, fd[1], 1); posix_spawn_file_actions_addopen(&to, 2, "/dev/null", O_WRONLY, 0);
    pid_t p; int failed = posix_spawnp(&p, "curl", &to, nullptr, (char *const *)args, environ);
    posix_spawn_file_actions_destroy(&to); close(fd[1]); string out; char block[65536]; int status = 1;
    if (failed) { s_no_curl = failed == ENOENT; close(fd[0]); return ""; }
    for (ssize_t n; (n = read(fd[0], block, sizeof block)) != 0; ) { if (n > 0) out.append(block, (size_t)n); else if (errno != EINTR) break; }
    close(fd[0]); while (waitpid(p, &status, 0) < 0 && errno == EINTR) { }
    return status ? "" : out;
}
static bool write_file(const string &path, const string &data)      // whole or not at all, in case the game is reading them
{
    string part = path + ".part"; FILE *f = fopen(part.c_str(), "wb"); if (!f) return false;
    bool fine = fwrite(data.data(), 1, data.size(), f) == data.size(); fine &= !fclose(f);
    return fine && !rename(part.c_str(), path.c_str());
}
static bool is_picture(const string &d) { int w, h, c; return stbi_info_from_memory((const stbi_uc *)d.data(), (int)d.size(), &w, &h, &c) != 0; }
static bool exists(const string &p) { return !access(p.c_str(), F_OK); }
static string escaped(const string &s) { string o; char t[4]; for (unsigned char c : s) if (isalnum(c)) o += (char)c; else { snprintf(t, sizeof t, "%%%02X", c); o += t; } return o; }
static void tell(const string &news) { static std::mutex one; std::lock_guard<std::mutex> lock(one); printf("/pictures-%s\n", news.c_str()); fflush(stdout); }

// ---- the pictures ----
static std::vector<string> from_league(const string &id)
{
    std::vector<string> places; string data = fetch(s_media + id); Json all = parse(data);
    if (all.named.count("SiteKit")) s_answers++;
    std::vector<const Json *> media; const Json &player = all["SiteKit"]["Player"];
    for (const Json &m : player.list) {
        string title = m["title"].text; for (char &c : title) c = (char)tolower((unsigned char)c);
        if (!m["url"].text.empty() && m["deleted"].text != "1" && title.find("placeholder") == string::npos) media.push_back(&m);
    }
    std::stable_sort(media.begin(), media.end(), [](const Json *a, const Json *b) {       // the league's choice, then from new to old
        bool x = (*a)["is_primary"].text == "1", y = (*b)["is_primary"].text == "1"; return x != y ? x : atoi((*a)["id"].text.c_str()) > atoi((*b)["id"].text.c_str()); });
    for (const Json *m : media) places.push_back((*m)["url"].text);
    places.push_back(s_assets + "/240x240/" + id + ".jpg");
    return places;
}
static std::vector<string> from_wikipedia(const string &name)
{
    std::vector<string> places;
    for (const string &title : { name, name + " (ice hockey)" }) {
        Json all = parse(fetch(s_wikipedia + escaped(title)));
        for (const auto &page : all["query"]["pages"].named)
            if (page.second["extract"].text.find("ice hockey") != string::npos && !page.second["original"]["source"].text.empty()) places.push_back(page.second["original"]["source"].text);       // not someone else of that name
    }
    return places;
}
static bool one(const std::vector<string> &p, const string &photos)
{
    std::vector<uint32_t> out((size_t)FACE_SIZE * FACE_SIZE), best; std::vector<string> places = from_league(p[0]); bool asked = false;
    for (size_t i = 0; ; i++) {
        if (i == places.size()) { if (asked) break; asked = true; for (auto &w : from_wikipedia(p[3])) places.push_back(w); if (i == places.size()) break; }
        if (places[i].compare(0, 4, "http")) continue;
        string data = fetch(places[i]); int w, h, c; stbi_uc *px = stbi_load_from_memory((const stbi_uc *)data.data(), (int)data.size(), &w, &h, &c, 4); if (!px) continue;
        int by = std::max(1, std::max(w, h) / 1400), W = w / by, H = h / by; std::vector<uint32_t> in((size_t)W * H);
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            unsigned sum[4] = { 0, 0, 0, 0 }, n = (unsigned)(by * by);
            for (int j = 0; j < by; j++) for (int k = 0; k < by; k++) for (int z = 0; z < 4; z++) sum[z] += px[(((size_t)y * by + j) * w + x * by + k) * 4 + z];
            in[(size_t)y * W + x] = (sum[3] / n) << 24 | (sum[0] / n) << 16 | (sum[1] / n) << 8 | sum[2] / n;
        }
        stbi_image_free(px);
        int how = face_fit(in.data(), W, H, out.data());
        if (how != FACE_NONE && (best.empty() || how == FACE_GOOD)) best = out;
        if (how == FACE_GOOD) break;
    }
    if (best.empty()) return false;
    std::vector<uint8_t> rgb; for (uint32_t v : best) { rgb.push_back((uint8_t)(v >> 16)); rgb.push_back((uint8_t)(v >> 8)); rgb.push_back((uint8_t)v); }
    string jpg; stbi_write_jpg_to_func([](void *to, void *d, int n) { ((string *)to)->append((char *)d, (size_t)n); }, &jpg, FACE_SIZE, FACE_SIZE, 3, rgb.data(), 95);
    string file = photos + "/" + p[1] + "-" + p[2]; if (!write_file(file + ".jpg", jpg)) return false;
    unlink((file + ".png").c_str());        // the game would use it first
    return true;
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "pictures <roster folder> [asked]\n"); return 2; }
    string roster = argv[1], photos = roster + "/photos", logos = roster + "/logos"; mkdir(roster.c_str(), 0755); mkdir(photos.c_str(), 0755); mkdir(logos.c_str(), 0755);
    if (const char *test = getenv("NHL94_PICTURES_FROM")) { s_assets = test; s_media = s_assets + "/media/"; s_wikipedia = s_assets + "/wiki/"; s_badge = s_assets + "/badge"; }      // a stand-in, for testing
    std::vector<std::vector<string>> players, jobs; std::istringstream lines(ROSTER_SOURCE); string line; std::getline(lines, line);
    while (std::getline(lines, line)) { std::vector<string> f; std::istringstream row(line); for (string c; std::getline(row, c, ','); ) f.push_back(c); if (f.size() > 3) players.push_back(f); }
    for (const char *l : { "BOS 1.png", "DET 10.png", "HAM 11.png", "MIN 2.jpg", "MTL 3.png", "NY 4.png", "OTT 5.png", "SJ 13.png", "SEA 8.png", "TOR 6.png", "VAN 9.png", "VGS 12.png" }) { string t = l; size_t s = t.find(' '); jobs.push_back({ t.substr(0, s), s_assets + "/logos/" + t.substr(s + 1) }); }
    jobs.push_back({ "PWHL", s_badge });
    string of = "-of-" + std::to_string(players.size()) + ".getting"; tell("0" + of);
    auto each = [](size_t n, auto work) { std::atomic<size_t> next { 0 }; std::vector<std::thread> workers; for (int t = 0; t < 4; t++) workers.emplace_back([&] { for (size_t i; (i = next++) < n; ) work(i); }); for (auto &w : workers) w.join(); };
    each(jobs.size(), [&](size_t i) {       // the logos first: the launcher waits for them before it starts the game
        const auto &j = jobs[i]; if (exists(logos + "/" + j[0] + ".png") || exists(logos + "/" + j[0] + ".jpg")) return;
        for (int again = 0; again < 2; again++) { string d = fetch(j[1]); if (is_picture(d)) { write_file(logos + "/" + j[0] + (d[0] == '\x89' ? ".png" : ".jpg"), d); break; } }
    });
    tell("logos-tried.getting");
    if (exists(roster + "/pictures.done") && !(argc > 2 && *argv[2])) { tell("only-logos.got"); return 0; }       // the photos came before
    each(players.size(), [&](size_t i) { if (one(players[i], photos)) s_found++; tell(std::to_string(++s_done) + of); });
    int all = (int)players.size(); bool reached = s_answers * 10 >= all * 9;        // if not, the launcher tries again next time
    if (reached) write_file(roster + "/pictures.done", "1\n");
    tell(s_no_curl ? "no-curl.got" : !s_found ? "0-missing-0.got" : std::to_string(s_found) + "-missing-" + std::to_string(all - s_found) + ".got");
    return 0;
}
