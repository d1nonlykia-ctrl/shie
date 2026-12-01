// Tahanan - Boarding House Manager (console version)
// Build: g++ -std=c++17 -O2 -o tahanan tahanan.cpp
// Run:   ./tahanan
//
// Features: sign in / create account / guest / mobile number / Google & Facebook (demo), rooms, tenants, monthly rent payments.
// Data is saved in text files next to the program (users.txt, data_<user>.txt).
// NOTE: passwords are hashed with std::hash, which is fine for a learning
// project but NOT secure. Use a real library (bcrypt/argon2) for production.

#include <algorithm>
#include <ctime>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace std;

struct Room   { int id; string name; int rate; };
struct Tenant { int id; string name; string phone; int room; };  // room 0 = none

struct Store {
    vector<Room> rooms;
    vector<Tenant> tenants;
    map<pair<int, string>, string> paid;  // (tenant id, "YYYY-MM") -> payment method
    string file;
};

static const vector<string> METHODS = {"Cash", "GCash", "Maya", "Bank transfer"};

// ---------- helpers ----------
static string readLine(const string& prompt) {
    cout << prompt;
    string s;
    getline(cin, s);
    if (!cin) exit(0);
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

static int readInt(const string& prompt, int lo, int hi) {
    while (true) {
        string s = readLine(prompt);
        try {
            size_t pos;
            int v = stoi(s, &pos);
            if (pos == s.size() && v >= lo && v <= hi) return v;
        } catch (...) {}
        cout << "  Enter a whole number from " << lo << " to " << hi << ".\n";
    }
}

static string currentMonth() {
    time_t t = time(nullptr);
    char buf[8];
    strftime(buf, sizeof buf, "%Y-%m", localtime(&t));
    return buf;
}

static bool validMonth(const string& m) {
    if (m.size() != 7 || m[4] != '-') return false;
    for (int i : {0, 1, 2, 3, 5, 6}) if (!isdigit((unsigned char)m[i])) return false;
    int mm = stoi(m.substr(5));
    return mm >= 1 && mm <= 12;
}

static string peso(int n) {
    string s = to_string(n), out;
    int c = 0;
    for (int i = (int)s.size() - 1; i >= 0; --i) {
        out += s[i];
        if (++c % 3 == 0 && i > 0) out += ',';
    }
    reverse(out.begin(), out.end());
    return "PHP " + out;
}

static int nextId(const vector<Room>& v) { int m = 0; for (auto& x : v) m = max(m, x.id); return m + 1; }
static int nextId(const vector<Tenant>& v) { int m = 0; for (auto& x : v) m = max(m, x.id); return m + 1; }

static Room* findRoom(Store& s, int id) {
    for (auto& r : s.rooms) if (r.id == id) return &r;
    return nullptr;
}
static Tenant* tenantInRoom(Store& s, int roomId) {
    for (auto& t : s.tenants) if (t.room == roomId) return &t;
    return nullptr;
}

// ---------- persistence ----------
static vector<string> split(const string& line, char d) {
    vector<string> out;
    string cur;
    stringstream ss(line);
    while (getline(ss, cur, d)) out.push_back(cur);
    return out;
}

static string clean(string s) {  // keep tabs/newlines out of saved fields
    replace(s.begin(), s.end(), '\t', ' ');
    replace(s.begin(), s.end(), '\n', ' ');
    return s;
}

static void save(const Store& s) {
    if (s.file.empty()) return;  // guest mode: nothing is saved
    ofstream f(s.file);
    if (!f) { cout << "  Warning: could not save to " << s.file << "\n"; return; }
    for (auto& r : s.rooms)   f << "R\t" << r.id << '\t' << clean(r.name) << '\t' << r.rate << '\n';
    for (auto& t : s.tenants) f << "T\t" << t.id << '\t' << clean(t.name) << '\t' << clean(t.phone) << '\t' << t.room << '\n';
    for (auto& p : s.paid)    f << "P\t" << p.first.first << '\t' << p.first.second << '\t' << clean(p.second) << '\n';
}

static void load(Store& s) {
    ifstream f(s.file);
    if (!f) { save(s); return; }  // new account: start empty
    string line;
    while (getline(f, line)) {
        auto p = split(line, '\t');
        try {
            if (p[0] == "R" && p.size() >= 4) s.rooms.push_back({stoi(p[1]), p[2], stoi(p[3])});
            else if (p[0] == "T" && p.size() >= 5) s.tenants.push_back({stoi(p[1]), p[2], p[3], stoi(p[4])});
            else if (p[0] == "P" && p.size() >= 3) s.paid[{stoi(p[1]), p[2]}] = p.size() >= 4 ? p[3] : string("Cash");
        } catch (...) {}  // skip damaged lines
    }
}

// ---------- accounts ----------
static string hashPw(const string& user, const string& pw) {
    return to_string(hash<string>{}("tahanan|" + user + "|" + pw));
}

static map<string, string> loadUsers() {
    map<string, string> m;
    ifstream f("users.txt");
    string line;
    while (getline(f, line)) {
        auto p = split(line, '\t');
        if (p.size() == 2) m[p[0]] = p[1];
    }
    return m;
}

static void saveUsers(const map<string, string>& m) {
    ofstream f("users.txt");
    for (auto& kv : m) f << kv.first << '\t' << kv.second << '\n';
}

static bool validUsername(const string& u) {
    if (u.size() < 3 || u.size() > 20) return false;
    return all_of(u.begin(), u.end(), [](unsigned char c) { return isalnum(c) || c == '_'; });
}

static string dataFile(const string& user) {
    if (user.find(':') == string::npos) return "data_" + user + ".txt";
    static const char* hexd = "0123456789abcdef";
    string h;
    for (unsigned char ch : user) { h += hexd[ch >> 4]; h += hexd[ch & 15]; }
    return "data_" + h + ".txt";
}

static bool authenticate(string& userOut, bool& guest) {
    while (true) {
        cout << "\n=== Tahanan ===\nRooms, tenants and rent, all in one calm place.\n\n"
             << "1) Sign in\n2) Create account\n3) Continue as guest (nothing is saved)\n"
             << "4) Continue with Google (demo)\n5) Continue with Facebook (demo)\n6) Use mobile number\n0) Quit\n";
        int c = readInt("Choose: ", 0, 6);
        if (c == 0) return false;
        if (c == 3) {
            userOut = "guest";
            guest = true;
            cout << "  Guest mode: nothing you enter will be saved.\n";
            return true;
        }
        guest = false;
        if (c >= 4) {
            auto users = loadUsers();
            string key;
            if (c == 6) {
                string ph = readLine("Mobile number (for example 09171234567): ");
                ph.erase(remove_if(ph.begin(), ph.end(), [](unsigned char ch) { return ch == ' ' || ch == '-'; }), ph.end());
                size_t digits = count_if(ph.begin(), ph.end(), [](unsigned char ch) { return isdigit(ch); });
                bool ok = digits >= 10 && digits <= 13 && digits + (ph[0] == '+' ? 1 : 0) == ph.size();
                if (!ok) { cout << "  Enter a valid mobile number.\n"; continue; }
                key = "phone:" + ph;
                string pw = readLine("Password: ");
                auto it = users.find(key);
                if (it != users.end()) {
                    if (it->second != hashPw(key, pw)) { cout << "  Wrong number or password.\n"; continue; }
                } else {
                    if (pw.size() < 6) { cout << "  New number: choose a password of at least 6 characters.\n"; continue; }
                    users[key] = hashPw(key, pw);
                    saveUsers(users);
                    cout << "  Account created.\n";
                }
            } else {
                string name = (c == 4) ? "google" : "facebook";
                string em = readLine((c == 4 ? string("Google") : string("Facebook")) + " email: ");
                transform(em.begin(), em.end(), em.begin(), [](unsigned char ch) { return tolower(ch); });
                size_t at = em.find('@');
                if (at == string::npos || at == 0 || em.find('.', at) == string::npos) {
                    cout << "  Enter a valid email address.\n";
                    continue;
                }
                key = name + ":" + em;
                auto it = users.find(key);
                if (it != users.end() && it->second != "-") { cout << "  That email is already used for a password account.\n"; continue; }
                if (it == users.end()) { users[key] = "-"; saveUsers(users); cout << "  Account created.\n"; }
                cout << "  Demo sign-in: this email is not verified with " << name << ".\n";
            }
            userOut = key;
            return true;
        }
        auto users = loadUsers();
        string u = readLine("Username: ");
        transform(u.begin(), u.end(), u.begin(), [](unsigned char ch) { return tolower(ch); });
        string pw = readLine("Password: ");
        if (c == 1) {
            auto it = users.find(u);
            if (it == users.end() || it->second != hashPw(u, pw)) {
                cout << "  Wrong username or password.\n";
                continue;
            }
        } else {
            if (!validUsername(u)) { cout << "  Username must be 3-20 letters, numbers or underscores.\n"; continue; }
            if (pw.size() < 6) { cout << "  Password must be at least 6 characters.\n"; continue; }
            if (users.count(u)) { cout << "  That username is taken. Sign in instead.\n"; continue; }
            users[u] = hashPw(u, pw);
            saveUsers(users);
            cout << "  Account created.\n";
        }
        userOut = u;
        return true;
    }
}

// ---------- screens ----------
static void dashboard(Store& s, const string& month) {
    int occ = 0, got = 0, due = 0;
    for (auto& r : s.rooms) if (tenantInRoom(s, r.id)) ++occ;
    for (auto& t : s.tenants) {
        Room* r = findRoom(s, t.room);
        if (!r) continue;
        (s.paid.count({t.id, month}) ? got : due) += r->rate;
    }
    cout << "\n--- " << month << " ---\n"
         << "Rooms occupied: " << occ << " / " << s.rooms.size() << "\n"
         << "Tenants:        " << s.tenants.size() << "\n"
         << "Collected:      " << peso(got) << "\n"
         << "Still due:      " << peso(due) << "\n";
}

static void listRooms(Store& s) {
    if (s.rooms.empty()) { cout << "\nNo rooms yet. Add your first room.\n"; return; }
    cout << "\n" << left << setw(5) << "ID" << setw(16) << "Room" << setw(14) << "Rent" << "Tenant\n";
    for (auto& r : s.rooms) {
        Tenant* t = tenantInRoom(s, r.id);
        cout << left << setw(5) << r.id << setw(16) << r.name << setw(14) << peso(r.rate)
             << (t ? t->name : "Vacant") << "\n";
    }
}

static void addRoom(Store& s) {
    string n = readLine("Room name: ");
    if (n.empty()) { cout << "  Name cannot be empty.\n"; return; }
    int rate = readInt("Monthly rent (PHP): ", 0, 10000000);
    s.rooms.push_back({nextId(s.rooms), n, rate});
    save(s);
    cout << "  Added " << n << ".\n";
}

static void removeRoom(Store& s) {
    listRooms(s);
    if (s.rooms.empty()) return;
    int id = readInt("Room ID to remove (0 to cancel): ", 0, 1000000);
    if (id == 0) return;
    auto it = find_if(s.rooms.begin(), s.rooms.end(), [&](const Room& r) { return r.id == id; });
    if (it == s.rooms.end()) { cout << "  No room with that ID.\n"; return; }
    for (auto& t : s.tenants) if (t.room == id) t.room = 0;
    s.rooms.erase(it);
    save(s);
    cout << "  Room removed.\n";
}

static void listTenants(Store& s) {
    if (s.tenants.empty()) { cout << "\nNo tenants yet. Add a tenant and assign a room.\n"; return; }
    cout << "\n" << left << setw(5) << "ID" << setw(22) << "Name" << setw(18) << "Phone" << "Room\n";
    for (auto& t : s.tenants) {
        Room* r = findRoom(s, t.room);
        cout << left << setw(5) << t.id << setw(22) << t.name << setw(18) << (t.phone.empty() ? "-" : t.phone)
             << (r ? r->name : "No room") << "\n";
    }
}

static void addTenant(Store& s) {
    vector<Room*> vacant;
    for (auto& r : s.rooms) if (!tenantInRoom(s, r.id)) vacant.push_back(&r);
    if (vacant.empty()) { cout << "  No vacant rooms. Add a room first.\n"; return; }
    string n = readLine("Tenant name: ");
    if (n.empty()) { cout << "  Name cannot be empty.\n"; return; }
    string ph = readLine("Phone (optional): ");
    cout << "Vacant rooms:\n";
    for (auto* r : vacant) cout << "  " << r->id << ") " << r->name << " - " << peso(r->rate) << "\n";
    int rid = readInt("Room ID: ", 1, 1000000);
    bool ok = any_of(vacant.begin(), vacant.end(), [&](Room* r) { return r->id == rid; });
    if (!ok) { cout << "  Choose one of the vacant rooms listed.\n"; return; }
    s.tenants.push_back({nextId(s.tenants), n, ph, rid});
    save(s);
    cout << "  Added " << n << ".\n";
}

static void removeTenant(Store& s) {
    listTenants(s);
    if (s.tenants.empty()) return;
    int id = readInt("Tenant ID to remove (0 to cancel): ", 0, 1000000);
    if (id == 0) return;
    auto it = find_if(s.tenants.begin(), s.tenants.end(), [&](const Tenant& t) { return t.id == id; });
    if (it == s.tenants.end()) { cout << "  No tenant with that ID.\n"; return; }
    for (auto p = s.paid.begin(); p != s.paid.end();) p = (p->first.first == id) ? s.paid.erase(p) : next(p);
    s.tenants.erase(it);
    save(s);
    cout << "  Tenant removed.\n";
}

static void payments(Store& s, string& month) {
    while (true) {
        if (s.tenants.empty()) { cout << "\nAdd tenants first to track their rent.\n"; return; }
        cout << "\nRent for " << month << "\n"
             << left << setw(5) << "ID" << setw(22) << "Tenant" << setw(14) << "Room" << setw(14) << "Rent" << "Status\n";
        for (auto& t : s.tenants) {
            Room* r = findRoom(s, t.room);
            cout << left << setw(5) << t.id << setw(22) << t.name << setw(14) << (r ? r->name : "-")
                 << setw(14) << (r ? peso(r->rate) : "-") << (s.paid.count({t.id, month}) ? "Paid (" + s.paid.at({t.id, month}) + ")" : string("Unpaid")) << "\n";
        }
        cout << "\n1) Mark paid / unpaid\n2) Change month\n0) Back\n";
        int c = readInt("Choose: ", 0, 2);
        if (c == 0) return;
        if (c == 1) {
            int id = readInt("Tenant ID: ", 1, 1000000);
            bool exists = any_of(s.tenants.begin(), s.tenants.end(), [&](const Tenant& t) { return t.id == id; });
            if (!exists) { cout << "  No tenant with that ID.\n"; continue; }
            pair<int, string> k{id, month};
            if (s.paid.count(k)) { s.paid.erase(k); cout << "  Marked unpaid.\n"; }
            else {
                cout << "Payment method:\n";
                for (size_t i = 0; i < METHODS.size(); ++i) cout << "  " << i + 1 << ") " << METHODS[i] << "\n";
                int m = readInt("Choose: ", 1, (int)METHODS.size());
                s.paid[k] = METHODS[m - 1];
                cout << "  Marked paid (" << METHODS[m - 1] << ").\n";
            }
            save(s);
        } else {
            string m = readLine("Month (YYYY-MM): ");
            if (validMonth(m)) month = m; else cout << "  Use the format YYYY-MM, for example 2026-11.\n";
        }
    }
}

int main() {
    string user;
    bool guest = false;
    if (!authenticate(user, guest)) return 0;

    Store s;
    s.file = guest ? string() : dataFile(user);
    load(s);
    string month = currentMonth();
    cout << "\nWelcome, " << user << ".\n";

    while (true) {
        dashboard(s, month);
        cout << "\n1) Rooms\n2) Add room\n3) Remove room\n4) Tenants\n5) Add tenant\n6) Remove tenant\n"
             << "7) Rent payments\n8) Sign out\n0) Quit\n";
        switch (readInt("Choose: ", 0, 8)) {
            case 1: listRooms(s); break;
            case 2: addRoom(s); break;
            case 3: removeRoom(s); break;
            case 4: listTenants(s); break;
            case 5: addTenant(s); break;
            case 6: removeTenant(s); break;
            case 7: payments(s, month); break;
            case 8:
                cout << "\nSigned out.\n";
                if (!authenticate(user, guest)) return 0;
                s = Store();
                s.file = guest ? string() : dataFile(user);
                load(s);
                month = currentMonth();
                cout << "\nWelcome, " << user << ".\n";
                break;
            case 0: return 0;
        }
    }
}
