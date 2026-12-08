#include "ProjectImport.h"
#include "Model.h"
#include "TrackPresets.h"
#include "Theme.h"
#include "VideoSupport.h"

#include <map>
#include <set>

namespace fc::foreign
{
namespace
{
// quello che si legge da un progetto, con i tempi in secondi
struct Item
{
    juce::String file, name;
    double start = 0, offset = 0, length = 0, fadeIn = 0, fadeOut = 0, gain = 1.0;
    bool muted = false;
};
struct Lane
{
    juce::String name;
    double gain = 1.0, pan = 0.0;
    bool mute = false, solo = false;
    std::vector<Item> items;
};
struct Mark { double pos = 0, end = -1; juce::String name; };
struct Line { int number = 0; juce::String character, dialogue; double in = 0, out = 0; };
struct Doc
{
    std::vector<Lane> tracks;
    std::vector<Mark> markers;
    std::vector<Line> cues;
    juce::String video;
    double videoOffset = 0, tcStart = 0, fps = 0;
    juce::StringArray skipped;
    juce::String error;
    void skip (const juce::String& what) { skipped.addIfNotAlreadyThere (what); }
};

/** Il file citato dal progetto: dov'era, accanto al progetto, o con lo stesso nome in una sua sottocartella.
    Se non c'e' resta il percorso atteso: l'apertura lo segnala e si puo' ricollegare. */
struct Finder
{
    juce::File dir;
    std::map<juce::String, juce::String> cache;

    juce::String operator() (const juce::String& path, const juce::String& other = {})
    {
        auto& found = cache[path];
        if (found.isNotEmpty()) return found;
        for (auto& p : { path, other })
        {
            if (p.isEmpty()) continue;
            const auto f = juce::File::isAbsolutePath (p) ? juce::File (p) : dir.getChildFile (p.replaceCharacter ('\\', '/'));
            if (f.existsAsFile()) return found = f.getFullPathName();
        }
        const auto name = path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
        // shortcut: cerca per nome in tutta la cartella del progetto; se quella e' enorme conviene limitare la profondita'
        for (const auto& e : juce::RangedDirectoryIterator (dir, true, "*", juce::File::findFiles))
            if (e.getFile().getFileName() == name) return found = e.getFile().getFullPathName();
        return found = juce::File::isAbsolutePath (path) ? path : dir.getChildFile (path).getFullPathName();
    }
};

//==============================================================================
// Reaper: testo a blocchi "<NOME ...  >"
struct Node
{
    juce::StringArray tok;   // la riga divisa in parole (la prima e' il nome)
    juce::String raw;
    std::vector<Node> kids;
    bool block = false;

    juce::String key() const { return tok[0]; }
    double num (int i, double def = 0.0) const { return i < tok.size() ? tok[i].getDoubleValue() : def; }
    const Node* find (const char* k) const
    {
        for (auto& n : kids) if (n.key() == k) return &n;
        return nullptr;
    }
};

juce::StringArray words (const juce::String& s)
{
    juce::StringArray out;
    for (auto p = s.getCharPointer(); ! p.isEmpty();)
    {
        while (p.isWhitespace()) ++p;
        if (p.isEmpty()) break;
        const auto c = *p;
        const bool quoted = c == '"' || c == '\'' || c == '`';
        if (quoted) ++p;
        auto start = p;
        while (! p.isEmpty() && (quoted ? *p != c : ! p.isWhitespace())) ++p;
        out.add (juce::String (start, p));
        if (quoted && ! p.isEmpty()) ++p;
    }
    return out;
}

Node parseRpp (const juce::String& text)
{
    Node root;
    std::vector<Node*> stack { &root };
    for (auto& line : juce::StringArray::fromLines (text))
    {
        const auto l = line.trim();
        if (l.isEmpty()) continue;
        if (l == ">") { if (stack.size() > 1) stack.pop_back(); continue; }
        Node n;
        n.block = l.startsWithChar ('<');
        n.raw = n.block ? l.substring (1) : l;
        n.tok = words (n.raw);
        auto& kids = stack.back()->kids;
        kids.push_back (std::move (n));
        // il puntatore resta valido: finche' il blocco e' aperto il padre non riceve altri figli
        if (kids.back().block) stack.push_back (&kids.back());
    }
    return root;
}

void readReaperItem (const Node& item, Lane& lane, Doc& doc, Finder& find)
{
    const double pos = item.find ("POSITION") != nullptr ? item.find ("POSITION")->num (1) : 0.0;
    const double len = item.find ("LENGTH") != nullptr ? item.find ("LENGTH")->num (1) : 0.0;
    if (len <= 0.0) return;

    // un item puo' avere piu' take: dopo ogni riga "TAKE" cominciano i dati della successiva; vale quella "TAKE SEL"
    std::vector<std::vector<const Node*>> takes (1);
    int active = 0;
    for (auto& n : item.kids)
    {
        if (n.key() == "TAKE") { takes.emplace_back(); if (n.tok[1] == "SEL") active = (int) takes.size() - 1; }
        else takes.back().push_back (&n);
    }
    auto inTake = [&] (const char* k) -> const Node*
    {
        for (auto* n : takes[(size_t) active]) if (n->key() == k) return n;
        return nullptr;
    };

    const Node* source = inTake ("SOURCE");
    double sectionStart = 0.0;
    while (source != nullptr && source->tok[1] == "SECTION")
    {
        if (auto* s = source->find ("STARTPOS")) sectionStart += s->num (1);
        if (source->find ("MODE") != nullptr) doc.skip (TRANS ("audio al contrario"));
        source = source->find ("SOURCE");
    }

    if (source == nullptr || source->tok[1] == "EMPTY" || source->find ("FILE") == nullptr)
    {
        if (source != nullptr && source->tok[1] == "MIDI") { doc.skip (TRANS ("MIDI")); return; }
        // item di solo testo: e' una battuta
        const auto* notes = item.find ("NOTES");
        if (notes == nullptr) return;
        juce::StringArray lines;
        for (auto& n : notes->kids) lines.add (n.raw.fromFirstOccurrenceOf ("|", false, false).trim());
        lines.removeEmptyStrings();
        if (lines.isEmpty()) return;

        Line c;
        c.in = pos;
        c.out = pos + len;
        if (lines[0].startsWithIgnoreCase ("Cue ") && lines[0].substring (4).trim().getIntValue() > 0)
        {
            c.number = lines[0].substring (4).trim().getIntValue();
            c.character = lines[0].fromFirstOccurrenceOf (" - ", false, false).trim();
            lines.remove (0);
        }
        if (c.character.isEmpty() || c.character.equalsIgnoreCase ("N/A"))
            c.character = lane.name.equalsIgnoreCase ("ADR") ? juce::String() : lane.name;
        c.dialogue = lines.joinIntoString (" ");
        doc.cues.push_back (c);
        return;
    }

    const auto* ext = source->find ("EXT");
    if (ext == nullptr) ext = inTake ("EXT");
    juce::String original;
    if (ext != nullptr && ext->find ("ORIGINAL_FILENAME") != nullptr) original = ext->find ("ORIGINAL_FILENAME")->tok[1];

    Item it;
    it.file = find (source->find ("FILE")->tok[1], original);
    it.start = pos;
    it.length = len;
    it.offset = sectionStart + (inTake ("SOFFS") != nullptr ? inTake ("SOFFS")->num (1) : 0.0);
    if (auto* n = inTake ("NAME")) it.name = n->tok[1];
    if (auto* f = item.find ("FADEIN")) it.fadeIn = f->num (2);
    if (auto* f = item.find ("FADEOUT")) it.fadeOut = f->num (2);
    if (auto* m = item.find ("MUTE")) it.muted = m->num (1) != 0.0;
    if (auto* v = item.find ("VOLPAN")) it.gain = std::abs (v->num (1, 1.0)) * (active == 0 ? std::abs (v->num (3, 1.0)) : 1.0);
    if (auto* v = inTake ("TAKEVOLPAN")) it.gain *= std::abs (v->num (2, 1.0));
    if (auto* r = inTake ("PLAYRATE"); r != nullptr && std::abs (r->num (1, 1.0) - 1.0) > 1.0e-4) doc.skip (TRANS ("cambi di velocita'"));

    const juce::File file (it.file);
    if (video::isVideoFile (file) && file.existsAsFile())
    {
        const auto info = video::probe (file);
        if (info.ok && doc.video.isEmpty())
        {
            doc.video = it.file;
            doc.videoOffset = pos - it.offset;
            if (info.fpsKnown) doc.fps = info.fps;
        }
        if (info.ok && ! info.hasAudio) return;
    }
    lane.items.push_back (it);
}

Doc readReaper (const juce::File& f)
{
    Doc doc;
    const auto root = parseRpp (f.loadFileAsString());
    const auto* project = root.find ("REAPER_PROJECT");
    if (project == nullptr) { doc.error = TRANS ("Non e' un progetto di Reaper."); return doc; }

    Finder find { f.getParentDirectory(), {} };
    double projectFps = 0.0;
    std::map<int, size_t> regions;
    std::vector<Mark> marks;
    for (auto& n : project->kids)
    {
        if (n.key() == "PROJOFFS") doc.tcStart = n.num (1);
        else if (n.key() == "TIMEMODE") projectFps = n.num (4);
        else if (n.key() == "MARKER")   // MARKER id posizione nome flag(1 = regione) ...
        {
            const int id = (int) n.num (1);
            const bool region = (((int) n.num (4)) & 1) != 0;
            if (region && regions.count (id) != 0) { marks[regions[id]].end = n.num (2); regions.erase (id); continue; }
            if (region) regions[id] = marks.size();
            marks.push_back ({ n.num (2), -1.0, n.tok[3] });
        }
        else if (n.key() == "TRACK")
        {
            Lane lane;
            lane.name = n.find ("NAME") != nullptr ? n.find ("NAME")->tok[1] : juce::String();
            if (auto* v = n.find ("VOLPAN")) { lane.gain = v->num (1, 1.0); lane.pan = v->num (2); }
            if (auto* m = n.find ("MUTESOLO")) { lane.mute = m->num (1) != 0.0; lane.solo = m->num (2) != 0.0; }
            for (auto& k : n.kids)
            {
                if (k.key() == "ITEM") readReaperItem (k, lane, doc, find);
                else if (k.key() == "FXCHAIN" && k.find ("BYPASS") != nullptr) doc.skip (TRANS ("effetti e plug-in"));
                else if (k.block && k.key().contains ("ENV") && k.find ("PT") != nullptr) doc.skip (TRANS ("automazioni"));
                else if (k.key() == "AUXRECV") doc.skip (TRANS ("mandate e bus"));
            }
            doc.tracks.push_back (std::move (lane));
        }
    }
    if (doc.fps <= 0.0) doc.fps = projectFps;

    // i marker che ripetono una battuta (stesso punto, "Cue N - ...") non servono: c'e' gia' il cue
    std::set<juce::int64> cueStarts;
    for (auto& c : doc.cues) cueStarts.insert (std::llround (c.in * 1000.0));
    for (auto& m : marks)
        if (! (m.name.startsWithIgnoreCase ("Cue ") && cueStarts.count (std::llround (m.pos * 1000.0)) != 0))
            doc.markers.push_back (m);
    return doc;
}

//==============================================================================
// Adobe Audition: XML, tempi in campioni della sessione
const juce::XmlElement* findDeep (const juce::XmlElement& e, const juce::String& tag)
{
    if (e.hasTagName (tag)) return &e;
    for (auto* c : e.getChildIterator())
        if (auto* r = findDeep (*c, tag)) return r;
    return nullptr;
}

double componentValue (const juce::XmlElement& parent, const juce::String& componentId, const juce::String& param, double def)
{
    for (auto* c : parent.getChildWithTagNameIterator ("component"))
        if (c->getStringAttribute ("componentID") == componentId)
            for (auto* p : c->getChildWithTagNameIterator ("parameter"))
                if (p->getStringAttribute ("name") == param) return p->getDoubleAttribute ("parameterValue", def);
    return def;
}

Doc readAudition (const juce::File& f)
{
    Doc doc;
    const auto xml = juce::parseXML (f);
    const auto* session = xml != nullptr ? findDeep (*xml, "session") : nullptr;
    const double rate = session != nullptr ? session->getDoubleAttribute ("sampleRate") : 0.0;
    if (rate <= 0.0) { doc.error = TRANS ("Non e' una sessione di Adobe Audition."); return doc; }

    Finder find { f.getParentDirectory(), {} };
    std::map<juce::String, juce::String> files;
    if (const auto* list = findDeep (*xml, "files"))
        for (auto* e : list->getChildWithTagNameIterator ("file"))
            files[e->getStringAttribute ("id")] = find (e->getStringAttribute ("relativePath"), e->getStringAttribute ("absolutePath"));

    const auto* tracks = findDeep (*session, "tracks");
    if (tracks == nullptr) return doc;
    for (auto* t : tracks->getChildWithTagNameIterator ("audioTrack"))
    {
        Lane lane;
        if (auto* p = t->getChildByName ("trackParameters")) lane.name = p->getChildElementAllSubText ("name", {});
        if (auto* a = t->getChildByName ("trackAudioParameters"))
        {
            lane.solo = a->getBoolAttribute ("solo");
            lane.gain = componentValue (*a, "Audition.Fader", "volume", 1.0) * componentValue (*a, "Audition.Fader", "static gain", 1.0);
            lane.mute = componentValue (*a, "Audition.Mute", "mute", 0.0) > 0.5;
            const double pan = componentValue (*a, "Audition.StereoPanner", "Pan", 0.0);
            lane.pan = std::abs (pan) > 1.0 ? pan / 100.0 : pan;   // shortcut: scala non verificata con un pan spostato
        }
        for (auto* c : t->getChildWithTagNameIterator ("audioClip"))
        {
            const double in = c->getDoubleAttribute ("sourceInPoint"), out = c->getDoubleAttribute ("sourceOutPoint");
            const double start = c->getDoubleAttribute ("startPoint"), end = c->getDoubleAttribute ("endPoint");
            const auto file = files.find (c->getStringAttribute ("fileID"));
            if (file == files.end() || end <= start) continue;
            Item it;
            it.file = file->second;
            it.name = c->getStringAttribute ("name");
            it.start = start / rate;
            it.length = (end - start) / rate;
            it.offset = in / rate;
            if (out > in && std::abs ((out - in) - (end - start)) > rate * 0.01) doc.skip (TRANS ("cambi di velocita'"));
            it.gain = componentValue (*c, "Audition.Fader", "volume", 1.0) * componentValue (*c, "Audition.Fader", "static gain", 1.0);
            it.muted = componentValue (*c, "Audition.Mute", "mute", 0.0) > 0.5;
            if (auto* fi = c->getChildByName ("fadeIn"))  it.fadeIn  = (fi->getDoubleAttribute ("endPoint") - fi->getDoubleAttribute ("startPoint")) / rate;
            if (auto* fo = c->getChildByName ("fadeOut")) it.fadeOut = (fo->getDoubleAttribute ("endPoint") - fo->getDoubleAttribute ("startPoint")) / rate;
            lane.items.push_back (it);
        }
        doc.tracks.push_back (std::move (lane));
    }
    if (findDeep (*xml, "xmpMetadata") != nullptr && xml->toString().contains ("xmpDM:markers")) doc.skip (TRANS ("marker"));
    return doc;
}

//==============================================================================
// AAF: un contenitore "compound file" di Microsoft con dentro gli oggetti AAF
struct Compound
{
    struct Entry
    {
        juce::String name;
        int type = 0;
        juce::uint8 classId[16] {};
        juce::uint32 left = 0, right = 0, child = 0, start = 0;
        juce::int64 size = 0;
    };

    juce::MemoryMappedFile map;
    const juce::uint8* data = nullptr;
    size_t total = 0, sector = 512;
    juce::uint32 cutoff = 4096;
    std::vector<juce::uint32> fat, miniFat;
    std::vector<Entry> entries;
    juce::MemoryBlock miniStream;

    static juce::uint32 u32 (const void* p) { return juce::ByteOrder::littleEndianInt (p); }
    static juce::uint16 u16 (const void* p) { return juce::ByteOrder::littleEndianShort (p); }

    explicit Compound (const juce::File& f) : map (f, juce::MemoryMappedFile::readOnly)
    {
        data = static_cast<const juce::uint8*> (map.getData());
        total = map.getSize();
        if (data == nullptr || total < 512) return;
        static const juce::uint8 ms[8] = { 0xd0, 0xcf, 0x11, 0xe0, 0xa1, 0xb1, 0x1a, 0xe1 }, aaf4k[8] = { 'A', 'A', 'F', 'B', 0x0d, 0x00, 'O', 'M' };
        if (std::memcmp (data, ms, 8) != 0 && std::memcmp (data, aaf4k, 8) != 0) return;
        const int shift = u16 (data + 30);
        if (shift != 9 && shift != 12) return;
        sector = (size_t) 1 << shift;
        cutoff = u32 (data + 56);

        // la tabella dei settori e' elencata nell'intestazione e, se non basta, in settori a catena
        std::vector<juce::uint32> fatSectors;
        for (int i = 0; i < 109; ++i) fatSectors.push_back (u32 (data + 76 + 4 * i));
        auto next = u32 (data + 68);
        for (auto n = juce::jmin<size_t> (u32 (data + 72), total / sector); n > 0; --n)   // il numero arriva dal file
        {
            const auto* s = sectorData (next);
            if (s == nullptr) break;
            for (size_t i = 0; i + 1 < sector / 4; ++i) fatSectors.push_back (u32 (s + 4 * i));
            next = u32 (s + sector - 4);
        }
        for (auto id : fatSectors)
            if (const auto* s = sectorData (id))
                for (size_t i = 0; i < sector / 4; ++i) fat.push_back (u32 (s + 4 * i));

        const auto dir = chain (u32 (data + 48), -1);
        for (size_t off = 0; off + 128 <= dir.getSize(); off += 128)
        {
            const auto* d = static_cast<const juce::uint8*> (dir.getData()) + off;
            Entry e;
            const int bytes = juce::jmin (64, (int) u16 (d + 64));
            for (int i = 0; i + 2 < bytes; i += 2) e.name += juce::String::charToString ((juce::juce_wchar) u16 (d + i));
            e.type = d[66];
            e.left = u32 (d + 68); e.right = u32 (d + 72); e.child = u32 (d + 76);
            std::memcpy (e.classId, d + 80, 16);
            e.start = u32 (d + 116);
            e.size = (juce::int64) u32 (d + 120) | (shift == 12 ? (juce::int64) u32 (d + 124) << 32 : 0);
            entries.push_back (e);
        }
        const auto mf = chain (u32 (data + 60), -1);
        for (size_t i = 0; i + 4 <= mf.getSize(); i += 4) miniFat.push_back (u32 (static_cast<const char*> (mf.getData()) + i));
        if (! entries.empty()) miniStream = chain (entries[0].start, entries[0].size);
    }

    bool ok() const { return ! entries.empty() && entries[0].type == 5; }

    const juce::uint8* sectorData (juce::uint32 id) const
    {
        const auto off = ((size_t) id + 1) * sector;
        return id < 0xfffffff0u && off + sector <= total ? data + off : nullptr;
    }

    juce::MemoryBlock chain (juce::uint32 id, juce::int64 size) const
    {
        juce::MemoryBlock out;
        juce::MemoryOutputStream os (out, false);
        size_t guard = 0;
        while (const auto* s = sectorData (id))
        {
            os.write (s, sector);
            if (id >= fat.size() || ++guard > fat.size() || (size >= 0 && (juce::int64) os.getDataSize() >= size)) break;
            id = fat[id];
        }
        os.flush();
        if (size >= 0 && (juce::int64) out.getSize() > size) out.setSize ((size_t) size);
        return out;
    }

    juce::MemoryBlock stream (int index) const
    {
        if (index < 0) return {};
        const auto& e = entries[(size_t) index];
        if (e.size >= (juce::int64) cutoff) return chain (e.start, e.size);
        juce::MemoryBlock out;
        auto id = e.start;
        for (size_t guard = 0; (juce::int64) out.getSize() < e.size && ((size_t) id + 1) * 64 <= miniStream.getSize() && guard <= miniFat.size(); ++guard)
        {
            out.append (static_cast<const char*> (miniStream.getData()) + (size_t) id * 64, 64);
            if (id >= miniFat.size()) break;
            id = miniFat[id];
        }
        if ((juce::int64) out.getSize() > e.size) out.setSize ((size_t) e.size);
        return out;
    }

    int child (int storage, const juce::String& name) const
    {
        if (storage < 0) return -1;
        std::vector<juce::uint32> todo { entries[(size_t) storage].child };
        for (size_t guard = 0; ! todo.empty() && guard <= entries.size(); ++guard)   // i figli formano un albero binario
        {
            const auto i = todo.back();
            todo.pop_back();
            if (i >= entries.size()) continue;
            if (entries[i].name.equalsIgnoreCase (name)) return (int) i;
            todo.push_back (entries[i].left);
            todo.push_back (entries[i].right);
        }
        return -1;
    }
};

/** Un oggetto AAF: una cartella del contenitore con le sue proprieta' (identificate da un numero). */
struct Obj
{
    struct Prop { int form = 0; juce::MemoryBlock value; };

    const Compound* file = nullptr;
    int index = -1;
    std::map<int, Prop> props;

    Obj() = default;
    Obj (const Compound& f, int i) : file (&f), index (i)
    {
        const auto p = f.stream (f.child (i, "properties"));
        const auto* d = static_cast<const juce::uint8*> (p.getData());
        if (p.getSize() < 4 || d[0] != 'L') return;   // shortcut: solo little-endian, come scrivono Logic, Pro Tools e Resolve
        const int n = Compound::u16 (d + 2);
        size_t off = 4 + (size_t) n * 6;
        for (int k = 0; k < n && off <= p.getSize(); ++k)
        {
            const auto* e = d + 4 + k * 6;
            const size_t len = Compound::u16 (e + 4);
            if (off + len > p.getSize()) break;
            props[Compound::u16 (e)] = { Compound::u16 (e + 2), juce::MemoryBlock (d + off, len) };
            off += len;
        }
    }

    explicit operator bool() const { return index >= 0; }
    int classCode() const { return index >= 0 ? file->entries[(size_t) index].classId[7] : 0; }
    bool has (int pid) const { return props.count (pid) != 0; }
    juce::MemoryBlock raw (int pid) const { const auto it = props.find (pid); return it != props.end() ? it->second.value : juce::MemoryBlock(); }

    juce::int64 integer (int pid, juce::int64 def = 0) const
    {
        const auto v = raw (pid);
        if (v.getSize() == 8) return (juce::int64) juce::ByteOrder::littleEndianInt64 (v.getData());
        if (v.getSize() == 4) return (juce::int32) Compound::u32 (v.getData());
        if (v.getSize() == 2) return (juce::int16) Compound::u16 (v.getData());
        if (v.getSize() == 1) return static_cast<const juce::uint8*> (v.getData())[0];
        return def;
    }
    static double rationalAt (const void* p)
    {
        const auto den = (juce::int32) Compound::u32 (static_cast<const char*> (p) + 4);
        return den != 0 ? (double) (juce::int32) Compound::u32 (p) / den : 0.0;
    }
    double rational (int pid) const { const auto v = raw (pid); return v.getSize() == 8 ? rationalAt (v.getData()) : 0.0; }
    static juce::String utf16 (const juce::MemoryBlock& v, size_t from = 0)
    {
        juce::String s;
        const auto* d = static_cast<const juce::uint8*> (v.getData());
        for (size_t i = from; i + 1 < v.getSize() && (d[i] != 0 || d[i + 1] != 0); i += 2)
            s += juce::String::charToString ((juce::juce_wchar) Compound::u16 (d + i));
        return s;
    }
    juce::String text (int pid) const { return utf16 (raw (pid)); }

    Obj ref (int pid) const   // riferimento forte a un oggetto contenuto
    {
        const int i = index >= 0 && has (pid) ? file->child (index, text (pid)) : -1;
        return i >= 0 ? Obj (*file, i) : Obj();
    }
    std::vector<Obj> list (int pid) const   // vettore o insieme di oggetti: il file "nome index" ne elenca le chiavi
    {
        std::vector<Obj> out;
        const auto it = props.find (pid);
        if (it == props.end() || index < 0) return out;
        const auto name = utf16 (it->second.value);
        const auto idx = file->stream (file->child (index, name + " index"));
        const auto* d = static_cast<const juce::uint8*> (idx.getData());
        if (idx.getSize() < 12) return out;
        const bool set = it->second.form == 0x3a;
        const size_t head = set ? 15 : 12;
        const size_t step = set && idx.getSize() >= 15 ? 8 + (size_t) d[14] : 4;
        const auto n = Compound::u32 (d);
        for (juce::uint32 k = 0; k < n && head + k * step + 4 <= idx.getSize(); ++k)
        {
            const int i = file->child (index, name + "{" + juce::String::toHexString ((int) Compound::u32 (d + head + k * step)) + "}");
            if (i >= 0) out.emplace_back (*file, i);
        }
        return out;
    }
};

struct AafReader
{
    Compound file;
    Doc doc;
    juce::File mediaDir;
    Finder find;
    std::map<juce::String, Obj> mobById, dataById;
    std::map<juce::String, juce::String> mediaById;

    AafReader (const juce::File& f, const juce::File& dir) : file (f), mediaDir (dir), find { f.getParentDirectory(), {} } {}

    static juce::String key (const juce::MemoryBlock& b) { return juce::String::toHexString (b.getData(), (int) b.getSize(), 0); }
    static double editRate (const Obj& slot) { const double r = slot.rational (0x4b01); return r > 0.0 ? r : 48000.0; }

    /** Il valore del parametro "ampiezza" di un effetto (il guadagno), oppure 1. */
    double gainOf (const Obj& op)
    {
        for (auto& p : op.list (0x0b03))
        {
            const auto def = p.raw (0x4c01);
            if (def.getSize() < 16 || Compound::u32 (def.getData()) != 0xe4962321u) continue;
            // un valore fisso, oppure una curva: Logic la scrive anche quando non ha punti
            auto value = [] (const Obj& o, int pid, double def)
            {
                const auto v = o.raw (pid);   // 'L', tipo (16 byte), numeratore, denominatore
                return v.getSize() >= 25 ? Obj::rationalAt (static_cast<const char*> (v.getData()) + 17) : def;
            };
            if (p.has (0x4d01)) return value (p, 0x4d01, 1.0);
            const auto points = p.list (0x4e02);
            if (points.empty()) return 1.0;
            const double first = value (points.front(), 0x1a02, 1.0);
            for (auto& k : points)
                if (std::abs (value (k, 0x1a02, first) - first) > 1.0e-3) { doc.skip (TRANS ("automazioni")); break; }
            return first;
        }
        return 1.0;
    }

    /** L'audio di un SourceMob: il file indicato, oppure quello incorporato (estratto in 'mediaDir'). */
    juce::String mediaFor (const Obj& mob, const juce::String& id, const juce::String& name)
    {
        auto& done = mediaById[id];
        if (done.isNotEmpty()) return done;
        auto descriptor = mob.ref (0x4701);
        if (auto many = descriptor.list (0x3f01); ! many.empty()) descriptor = many.front();

        if (const auto data = dataById.find (id); data != dataById.end())
        {
            const auto bytes = file.stream (file.child (data->second.index, data->second.text (0x2702)));
            if (bytes.getSize() > 12)
            {
                const bool wav = std::memcmp (bytes.getData(), "RIFF", 4) == 0, aiff = std::memcmp (bytes.getData(), "FORM", 4) == 0;
                mediaDir.createDirectory();
                const auto out = mediaDir.getNonexistentChildFile (juce::File::createLegalFileName (name.isNotEmpty() ? name : juce::String ("audio")),
                                                                    aiff ? ".aif" : ".wav", false);
                juce::FileOutputStream os (out);
                if (os.openedOk())
                {
                    if (! wav && ! aiff)   // campioni senza intestazione: si aggiunge quella WAV
                    {
                        const int channels = juce::jmax (1, (int) descriptor.integer (0x3d07, 1));
                        const int bits = juce::jmax (8, (int) descriptor.integer (0x3d01, 24));
                        const int rate = juce::roundToInt (descriptor.rational (0x3d03) > 0 ? descriptor.rational (0x3d03) : descriptor.rational (0x3001));
                        os.write ("RIFF", 4); os.writeInt ((int) bytes.getSize() + 36); os.write ("WAVEfmt ", 8);
                        os.writeInt (16); os.writeShort (1); os.writeShort ((short) channels); os.writeInt (rate);
                        os.writeInt (rate * channels * bits / 8); os.writeShort ((short) (channels * bits / 8)); os.writeShort ((short) bits);
                        os.write ("data", 4); os.writeInt ((int) bytes.getSize());
                    }
                    os.write (bytes.getData(), bytes.getSize());
                    return done = out.getFullPathName();
                }
            }
        }
        for (auto& loc : descriptor.list (0x2f01))
        {
            auto url = loc.text (0x4001);
            if (url.isEmpty()) continue;
            if (url.startsWithIgnoreCase ("file:"))
            {
                url = juce::URL::removeEscapeChars (url.substring (5).replace ("+", "%2B"));
                url = url.trimCharactersAtStart ("/");
                if (url.startsWithIgnoreCase ("localhost/")) url = url.substring (10);
                if (! (url.length() > 1 && url[1] == ':')) url = "/" + url;   // "C:/..." resta com'e'
            }
            return done = find (url);
        }
        return {};
    }

    /** Segue un SourceClip fino al file: somma gli scostamenti lungo la catena (clip -> MasterMob -> SourceMob). */
    bool resolve (const Obj& clip, double rate, Item& item)
    {
        double offset = (double) clip.integer (0x1201) / rate;
        auto id = key (clip.raw (0x1101));
        auto slotId = clip.integer (0x1102);
        for (int depth = 0; depth < 8; ++depth)
        {
            const auto found = mobById.find (id);
            if (found == mobById.end()) return false;
            const auto& mob = found->second;
            if (item.name.isEmpty()) item.name = mob.text (0x4402);

            if (mob.has (0x4701))   // SourceMob: qui c'e' l'audio
            {
                auto descriptor = mob.ref (0x4701);
                if (descriptor.has (0x3001) && descriptor.rational (0x3001) < 1000.0) return false;   // video
                item.file = mediaFor (mob, id, item.name);
                item.offset = offset;
                return item.file.isNotEmpty();
            }
            Obj next;
            for (auto& slot : mob.list (0x4403))
                if (slot.integer (0x4801) == slotId)
                {
                    auto segment = slot.ref (0x4803);
                    while (segment && ! segment.has (0x1101))
                    {
                        const auto inner = segment.list (segment.has (0x1001) ? 0x1001 : 0x0b02);
                        segment = Obj();
                        for (auto& c : inner) if (c.has (0x1101) || c.has (0x0b02)) { segment = c; break; }
                    }
                    if (segment) { offset += (double) segment.integer (0x1201) / editRate (slot); next = segment; }
                    break;
                }
            if (! next) return false;
            id = key (next.raw (0x1101));
            slotId = next.integer (0x1102);
        }
        return false;
    }

    /** Aggiunge alla traccia il componente che comincia a 'pos' (in unita' della traccia); ritorna dove finisce. */
    void component (const Obj& c, double rate, double pos, double gain, Lane& lane, int depth)
    {
        if (depth > 8) return;
        const double length = (double) c.integer (0x0202) / rate;
        if (c.has (0x1001))   // Sequence
        {
            double at = pos, fade = 0.0;
            for (auto& k : c.list (0x1001))
            {
                const double len = (double) k.integer (0x0202) / rate;
                if (k.has (0x1802))   // Transition: i due vicini si sovrappongono per la sua durata
                {
                    if (! lane.items.empty()) lane.items.back().fadeOut = len;
                    at -= len;
                    fade = len;
                    continue;
                }
                const auto before = lane.items.size();
                component (k, rate, at, gain, lane, depth + 1);
                if (fade > 0.0 && lane.items.size() > before) lane.items[before].fadeIn = fade;
                fade = 0.0;
                at += len;
            }
        }
        else if (c.has (0x0b02))   // OperationGroup: un effetto attorno a un clip (o a tutta la traccia)
        {
            const double g = gain * gainOf (c);
            const auto inputs = c.list (0x0b02);
            if (! inputs.empty()) component (inputs.front(), rate, pos, g, lane, depth + 1);
        }
        else if (c.has (0x0f01))   // Selector: solo l'alternativa scelta
            component (c.ref (0x0f01), rate, pos, gain, lane, depth + 1);
        else if (c.has (0x1101))
        {
            Item item;
            if (! resolve (c, rate, item)) return;
            item.start = pos;
            item.length = length;
            item.gain = gain;
            item.fadeIn = (double) c.integer (0x1202) / rate;
            item.fadeOut = (double) c.integer (0x1204) / rate;
            if (length > 0.0) lane.items.push_back (item);
        }
    }

    Doc read()
    {
        const auto fail = TRANS ("Non riesco a leggere questo file AAF.");
        if (! file.ok()) { doc.error = fail; return doc; }
        const auto content = Obj (file, 0).ref (0x0002).ref (0x3b03);
        for (auto& m : content.list (0x1901)) mobById[key (m.raw (0x4401))] = m;
        for (auto& e : content.list (0x1902)) dataById[key (e.raw (0x2701))] = e;

        Obj composition;
        size_t most = 0;
        for (auto& [id, m] : mobById)
            if (m.classCode() == 0x35)
                if (const auto n = m.list (0x4403).size(); n >= most) { most = n; composition = m; }
        if (! composition) { doc.error = fail; return doc; }

        for (auto& slot : composition.list (0x4403))
        {
            const auto segment = slot.ref (0x4803);
            const double rate = editRate (slot);
            if (slot.has (0x4b01))   // traccia a tempo
            {
                if (segment.has (0x1501))   // timecode di inizio
                {
                    const auto fps = (double) segment.integer (0x1502);
                    if (fps > 0.0) { doc.tcStart = (double) segment.integer (0x1501) / fps; doc.fps = fps; }
                    continue;
                }
                Lane lane;
                lane.name = slot.text (0x4802);
                // un effetto che avvolge l'intera traccia e' il suo fader
                auto body = segment;
                if (body.has (0x0b02))
                {
                    lane.gain = gainOf (body);
                    const auto inputs = body.list (0x0b02);
                    body = inputs.empty() ? Obj() : inputs.front();
                }
                if (body) component (body, rate, 0.0, 1.0, lane, 0);
                // Logic divide una traccia stereo in due mono "nome -L" e "nome -R": ai lati tornano come prima
                if (lane.name.endsWith (" -L")) lane.pan = -1.0;
                if (lane.name.endsWith (" -R")) lane.pan = 1.0;
                if (! lane.items.empty()) doc.tracks.push_back (std::move (lane));
            }
            else if (segment)   // slot di eventi: marker
            {
                auto events = segment.has (0x1001) ? segment.list (0x1001) : std::vector<Obj> { segment };
                for (auto& e : events)
                    if (e.has (0x0601))
                        doc.markers.push_back ({ (double) e.integer (0x0601) / rate, -1.0, e.text (0x0602) });
            }
        }
        return doc;
    }
};

//==============================================================================
Result build (const Doc& doc)
{
    Result r;
    r.error = doc.error;
    r.skipped = doc.skipped;
    if (r.error.isNotEmpty()) return r;

    constexpr double rate = 48000.0;   // le posizioni del .adb: all'apertura si convertono nella frequenza del progetto
    auto samples = [] (double sec) { return (juce::int64) std::llround (juce::jmax (0.0, sec) * rate); };
    auto db = [] (double gain) { return juce::jlimit (-80.0, 24.0, (double) juce::Decibels::gainToDecibels (gain, -80.0)); };
    auto* root = new juce::DynamicObject();
    root->setProperty ("sampleRate", rate);

    juce::Array<juce::var> tracks;
    for (auto& lane : doc.tracks)
    {
        auto* t = new juce::DynamicObject();
        const auto name = lane.name.isNotEmpty() ? lane.name : "Audio " + juce::String (tracks.size() + 1);
        const auto lower = name.toLowerCase();
        const int type = lower.contains ("originale") || lower.contains ("original") || lower.contains ("guida") || lower.contains ("guide") ? TrackGuide
                       : lower.startsWith ("colonna") || lower.contains ("m&e") || lower.contains ("internazionale") ? TrackME : TrackNone;
        t->setProperty ("name", name);
        t->setProperty ("colour", theme::trackPalette[tracks.size() % theme::numPaletteColours].toString());
        t->setProperty ("trackType", type);
        t->setProperty ("outBus", roleOutBus (type));
        t->setProperty ("volumeDb", juce::jmin (12.0, db (lane.gain)));
        t->setProperty ("pan", juce::jlimit (-1.0, 1.0, lane.pan));
        t->setProperty ("mute", lane.mute);
        t->setProperty ("solo", lane.solo);
        juce::Array<juce::var> clips;
        for (auto& it : lane.items)
        {
            auto* c = new juce::DynamicObject();
            c->setProperty ("file", it.file);
            c->setProperty ("name", it.name);
            c->setProperty ("start", samples (it.start));
            c->setProperty ("offset", samples (it.offset));
            c->setProperty ("length", samples (it.length));
            c->setProperty ("gainDb", db (it.gain));
            c->setProperty ("fadeIn", samples (juce::jmin (it.fadeIn, it.length)));
            c->setProperty ("fadeOut", samples (juce::jmin (it.fadeOut, it.length)));
            c->setProperty ("muted", it.muted);
            clips.add (juce::var (c));
            ++r.clips;
        }
        t->setProperty ("clips", clips);
        tracks.add (juce::var (t));
    }
    root->setProperty ("tracks", tracks);
    r.tracks = tracks.size();

    juce::Array<juce::var> markers;
    for (auto& m : doc.markers)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("pos", samples (m.pos));
        if (m.end > m.pos) o->setProperty ("end", samples (m.end));
        o->setProperty ("name", m.name);
        markers.add (juce::var (o));
    }
    root->setProperty ("markers", markers);
    r.markers = markers.size();

    auto lines = doc.cues;
    std::stable_sort (lines.begin(), lines.end(), [] (const Line& a, const Line& b) { return a.in < b.in; });
    int highest = 0;
    for (auto& l : lines) highest = juce::jmax (highest, l.number);
    juce::Array<juce::var> cues;
    for (auto& l : lines)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", cues.size() + 1);
        o->setProperty ("number", l.number > 0 ? l.number : ++highest);
        o->setProperty ("character", l.character);
        o->setProperty ("dialogue", l.dialogue);
        o->setProperty ("in", samples (l.in));
        o->setProperty ("out", samples (l.out));
        cues.add (juce::var (o));
    }
    root->setProperty ("adrCues", cues);
    r.cues = cues.size();

    if (doc.video.isNotEmpty())
    {
        root->setProperty ("video", doc.video);
        root->setProperty ("videoOffset", doc.videoOffset);
    }
    if (doc.fps > 0.0) root->setProperty ("tcFormat", tcFormatForFps (doc.fps));
    root->setProperty ("tcStart", doc.tcStart);

    r.session = juce::var (root);
    if (r.clips == 0 && r.cues == 0 && r.markers == 0) r.error = TRANS ("Nel progetto non ci sono spezzoni, battute ne' marker.");
    return r;
}
} // namespace

Result read (const juce::File& project, const juce::File& mediaDir)
{
    if (project.hasFileExtension ("rpp"))  return build (readReaper (project));
    if (project.hasFileExtension ("sesx")) return build (readAudition (project));
    if (project.hasFileExtension ("aaf"))  return build (AafReader (project, mediaDir).read());
    Result r;
    r.error = TRANS ("Formato non riconosciuto.");
    return r;
}

} // namespace fc::foreign
