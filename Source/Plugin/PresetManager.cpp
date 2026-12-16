#include "PresetManager.h"

namespace zemlja
{
    namespace
    {
        juce::File& userDirOverride()
        {
            static juce::File dir;
            return dir;
        }

        constexpr const char* bankLetters = "ABCDE";
    }

    PresetManager::PresetManager (juce::AudioProcessorValueTreeState& state) : apvts (state)
    {
        refresh();
    }

    // =========================================================================
    //  Slots
    // =========================================================================
    bool PresetManager::isValidSlot (int slot) noexcept
    {
        const int bank = bankOf (slot), n = numberOf (slot);
        return bank >= 0 && bank < NumUserBanks && n / 10 >= 1 && n / 10 <= 8 && n % 10 >= 1 && n % 10 <= 8;
    }

    juce::String PresetManager::slotLabel (int slot)
    {
        if (! isValidSlot (slot)) return "U--";
        return juce::String::charToString ((juce::juce_wchar) bankLetters[bankOf (slot)]) + juce::String (numberOf (slot));
    }

    int PresetManager::slotFromIndex (int index) noexcept
    {
        const int bank = index / SlotsPerBank, i = index % SlotsPerBank;
        return makeSlot (bank, (i / 8 + 1) * 10 + (i % 8 + 1));
    }

    int PresetManager::indexFromSlot (int slot) noexcept
    {
        const int n = numberOf (slot);
        return bankOf (slot) * SlotsPerBank + (n / 10 - 1) * 8 + (n % 10 - 1);
    }

    // =========================================================================
    //  Storage location
    // =========================================================================
    void PresetManager::overrideUserDirectory (const juce::File& dir) { userDirOverride() = dir; }

    juce::File PresetManager::getUserDirectory()
    {
        if (userDirOverride() != juce::File())
        {
            userDirOverride().createDirectory();
            return userDirOverride();
        }

        auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        // JUCE returns ~/Library on macOS; presets belong in Application Support
        const auto legacy = base.getChildFile ("ZEMLJA").getChildFile ("Presets");
        base = base.getChildFile ("Application Support");
       #endif
        auto dir = base.getChildFile ("ZEMLJA").getChildFile ("Presets");
        dir.createDirectory();

       #if JUCE_MAC
        static bool migrated = false;      // one-time copy from the old 1.0 location
        if (! migrated) { migrated = true; migrateLegacyPresets (legacy, dir); }
       #endif
        return dir;
    }

    int PresetManager::migrateLegacyPresets (const juce::File& from, const juce::File& to)
    {
        if (! from.isDirectory()) return 0;
        to.createDirectory();
        int copied = 0;
        for (auto& f : from.findChildFiles (juce::File::findFiles, false, "*.zpreset"))
        {
            const auto target = to.getChildFile (f.getFileName());
            if (! target.existsAsFile() && f.copyFileTo (target)) ++copied;   // never overwrite, never delete
        }
        return copied;
    }

    // =========================================================================
    //  Files
    // =========================================================================
    juce::File PresetManager::fileFor (int slot, const juce::String& name) const
    {
        return getUserDirectory().getChildFile (slotLabel (slot) + " " + juce::File::createLegalFileName (name) + ".zpreset");
    }

    juce::Result PresetManager::writePresetFile (const juce::File& file, const juce::String& name, int slot, const ParamSnapshot& values)
    {
        juce::XmlElement xml ("ZemljaPreset");
        xml.setAttribute ("presetVersion", 2);
        xml.setAttribute ("presetName", name);
        xml.setAttribute ("slot", slot);
        for (int i = 0; i < NumParams; ++i)
            xml.setAttribute (paramSpecs[i].id, values.v[(size_t) i]);

        // Atomic write: write a temporary file next to the target, then swap it in
        juce::TemporaryFile temp (file);
        if (! xml.writeTo (temp.getFile()))
            return juce::Result::fail ("Could not write to " + file.getParentDirectory().getFullPathName());
        if (! temp.overwriteTargetFileWithTemporary())
            return juce::Result::fail ("Could not save " + file.getFileName());
        return juce::Result::ok();
    }

    ParamSnapshot PresetManager::readPresetFile (const juce::File& file, juce::String* nameOut, int* slotOut)
    {
        ParamSnapshot snap;   // defaults for anything the file doesn't mention (older versions)
        if (auto xml = juce::parseXML (file))
        {
            for (int i = 0; i < NumParams; ++i)
                if (xml->hasAttribute (paramSpecs[i].id))
                    snap.v[(size_t) i] = (float) xml->getDoubleAttribute (paramSpecs[i].id);
            if (nameOut) *nameOut = xml->getStringAttribute ("presetName", file.getFileNameWithoutExtension());
            if (slotOut) *slotOut = xml->getIntAttribute ("slot", 0);
        }
        return snap;
    }

    // =========================================================================
    //  Browsing
    // =========================================================================
    void PresetManager::refresh()
    {
        const auto previous = juce::isPositiveAndBelow (current, entries.size()) ? entries[current] : Entry();

        entries.clearQuick();
        const auto& factory = getFactoryPresets();
        for (int i = 0; i < (int) factory.size(); ++i)
            entries.add ({ factory[(size_t) i].name, factory[(size_t) i].category, true, i, {}, 0, factory[(size_t) i].number });

        juce::Array<Entry> users;
        for (auto& f : getUserDirectory().findChildFiles (juce::File::findFiles, false, "*.zpreset"))
        {
            int slot = 0;
            juce::String name;
            if (auto xml = juce::parseXML (f))
            {
                slot = xml->getIntAttribute ("slot", 0);
                name = xml->getStringAttribute ("presetName", f.getFileNameWithoutExtension());
            }
            else continue;   // unreadable file: skip it, never delete user data
            users.add ({ name, "User", false, -1, f, isValidSlot (slot) ? slot : 0, slotLabel (slot) });
        }
        std::sort (users.begin(), users.end(), [] (const Entry& a, const Entry& b)
        {
            const int sa = a.slot ? indexFromSlot (a.slot) : 100000, sb = b.slot ? indexFromSlot (b.slot) : 100000;
            return sa != sb ? sa < sb : a.name.compareIgnoreCase (b.name) < 0;
        });
        entries.addArray (users);

        // keep the selection on the same preset if it still exists
        for (int i = 0; i < entries.size(); ++i)
        {
            const auto& e = entries.getReference (i);
            if ((previous.factory && e.factory && e.factoryIndex == previous.factoryIndex)
                || (! previous.factory && ! e.factory && e.file == previous.file))
            { current = i; break; }
        }
    }

    int PresetManager::findUserEntry (int slot) const
    {
        for (int i = 0; i < entries.size(); ++i)
            if (! entries[i].factory && entries[i].slot == slot) return i;
        return -1;
    }

    juce::String PresetManager::getUserSlotName (int slot) const
    {
        const int i = findUserEntry (slot);
        return i >= 0 ? entries[i].name : juce::String();
    }

    int PresetManager::firstFreeUserSlot() const
    {
        for (int i = 0; i < UserCapacity; ++i)
            if (findUserEntry (slotFromIndex (i)) < 0) return slotFromIndex (i);
        return 0;
    }

    int PresetManager::getNumUserPresets() const
    {
        int n = 0;
        for (auto& e : entries) if (! e.factory) ++n;
        return n;
    }

    // =========================================================================
    //  Loading
    // =========================================================================
    void PresetManager::applySnapshot (const ParamSnapshot& s)
    {
        for (int i = 0; i < NumParams; ++i)
            if (auto* param = apvts.getParameter (paramSpecs[i].id))
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost (param->convertTo0to1 (s.v[(size_t) i]));
                param->endChangeGesture();
            }
    }

    ParamSnapshot PresetManager::readCurrentValues() const
    {
        ParamSnapshot s;
        for (int i = 0; i < NumParams; ++i)
            if (auto* raw = apvts.getRawParameterValue (paramSpecs[i].id))
                s.v[(size_t) i] = raw->load();
        return s;
    }

    void PresetManager::load (int index)
    {
        if (! juce::isPositiveAndBelow (index, entries.size())) return;
        const auto e = entries[index];

        applySnapshot (e.factory ? getFactoryPresets()[(size_t) e.factoryIndex].toSnapshot()
                                 : readPresetFile (e.file));
        current = index;
        setCurrentName (e.name);
    }

    // =========================================================================
    //  Writing
    // =========================================================================
    juce::Result PresetManager::saveUser (const juce::String& rawName, int slot, bool allowOverwrite)
    {
        const auto name = rawName.trim();
        if (name.isEmpty())        return juce::Result::fail ("Please enter a name.");
        if (! isValidSlot (slot))  return juce::Result::fail ("Invalid slot.");

        refresh();
        const int existing = findUserEntry (slot);
        if (existing >= 0 && ! allowOverwrite)
            return juce::Result::fail ("Slot " + slotLabel (slot) + " is used by \"" + entries[existing].name + "\".");

        const auto file = fileFor (slot, name);
        auto r = writePresetFile (file, name, slot, readCurrentValues());
        if (r.failed()) return r;

        if (existing >= 0 && entries[existing].file != file)
            entries[existing].file.deleteFile();          // replaced: old file of that slot goes away

        refresh();
        current = juce::jmax (0, findUserEntry (slot));
        setCurrentName (name);
        return juce::Result::ok();
    }

    juce::Result PresetManager::renameUser (int index, const juce::String& rawName)
    {
        const auto name = rawName.trim();
        if (! juce::isPositiveAndBelow (index, entries.size()) || entries[index].factory)
            return juce::Result::fail ("Only user presets can be renamed.");
        if (name.isEmpty()) return juce::Result::fail ("Please enter a name.");

        const auto e = entries[index];
        const bool wasCurrent = (index == current);
        juce::String oldName; int slot = 0;
        const auto values = readPresetFile (e.file, &oldName, &slot);
        if (! isValidSlot (slot)) slot = firstFreeUserSlot();

        const auto file = fileFor (slot, name);
        auto r = writePresetFile (file, name, slot, values);
        if (r.failed()) return r;
        if (file != e.file) e.file.deleteFile();

        refresh();
        if (wasCurrent) { current = juce::jmax (0, findUserEntry (slot)); setCurrentName (name); }
        return juce::Result::ok();
    }

    juce::Result PresetManager::moveUser (int index, int newSlot, bool allowOverwrite)
    {
        if (! juce::isPositiveAndBelow (index, entries.size()) || entries[index].factory)
            return juce::Result::fail ("Only user presets can be moved.");
        if (! isValidSlot (newSlot)) return juce::Result::fail ("Invalid slot.");

        const auto e = entries[index];
        if (e.slot == newSlot) return juce::Result::ok();
        const int occupant = findUserEntry (newSlot);
        if (occupant >= 0 && ! allowOverwrite)
            return juce::Result::fail ("Slot " + slotLabel (newSlot) + " is used by \"" + entries[occupant].name + "\".");

        juce::String name;
        const auto values = readPresetFile (e.file, &name);
        const auto file = fileFor (newSlot, name);
        auto r = writePresetFile (file, name, newSlot, values);
        if (r.failed()) return r;
        if (occupant >= 0 && entries[occupant].file != file) entries[occupant].file.deleteFile();
        if (file != e.file) e.file.deleteFile();

        const bool wasCurrent = (index == current);
        refresh();
        if (wasCurrent) current = juce::jmax (0, findUserEntry (newSlot));
        return juce::Result::ok();
    }

    juce::Result PresetManager::deleteUser (int index)
    {
        if (! juce::isPositiveAndBelow (index, entries.size()) || entries[index].factory)
            return juce::Result::fail ("Factory presets cannot be deleted.");
        if (! entries[index].file.deleteFile())
            return juce::Result::fail ("Could not delete " + entries[index].file.getFileName());
        refresh();
        current = juce::jlimit (0, entries.size() - 1, current);
        return juce::Result::ok();
    }

    // =========================================================================
    //  Current preset
    // =========================================================================
    int PresetManager::getCurrentUserSlot() const
    {
        if (juce::isPositiveAndBelow (current, entries.size()) && ! entries[current].factory) return entries[current].slot;
        return 0;
    }

    juce::String PresetManager::getCurrentNumber() const
    {
        return juce::isPositiveAndBelow (current, entries.size()) ? entries[current].number : juce::String ("--");
    }

    juce::String PresetManager::getCurrentName() const
    {
        const juce::ScopedLock sl (nameLock);
        return currentName;
    }

    void PresetManager::setCurrentName (const juce::String& n)
    {
        const juce::ScopedLock sl (nameLock);
        currentName = n;
    }
}
