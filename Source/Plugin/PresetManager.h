#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "../Presets/FactoryPresets.h"

namespace zemlja
{
    // =========================================================================
    //  Preset storage
    //
    //  Factory presets are compiled into the plugin and can never be modified.
    //  User presets live in a per-user folder outside the plugin installation,
    //  so they survive reinstalls and updates:
    //     macOS   ~/Library/Application Support/ZEMLJA/Presets
    //     Windows %APPDATA%\ZEMLJA\Presets
    //     Linux   ~/.config/ZEMLJA/Presets
    //
    //  User memory: 5 banks (A..E) x 64 slots numbered 11..88 = 320 presets.
    //  Slot code = bank * 100 + number   (A23 = 23, B23 = 123 ... E88 = 488).
    //  Each preset is one XML file "A23 Name.zpreset", written atomically.
    //
    //  Message thread only, except getCurrentName() which is thread-safe.
    // =========================================================================
    class PresetManager
    {
    public:
        static constexpr int NumUserBanks = 5;
        static constexpr int SlotsPerBank = 64;
        static constexpr int UserCapacity = NumUserBanks * SlotsPerBank;   // 320

        struct Entry
        {
            juce::String name, category;
            bool factory = true;
            int factoryIndex = -1;
            juce::File file;
            int slot = 0;              // user slot code (0 = none)
            juce::String number;       // "11".."88" (factory) or "A11".."E88" (user)
        };

        explicit PresetManager (juce::AudioProcessorValueTreeState& state);

        // ---- slot helpers ------------------------------------------------------
        static int  makeSlot (int bank, int number) noexcept { return bank * 100 + number; }
        static int  bankOf (int slot) noexcept   { return slot / 100; }
        static int  numberOf (int slot) noexcept { return slot % 100; }
        static bool isValidSlot (int slot) noexcept;
        static juce::String slotLabel (int slot);              // "A23"
        static int  slotFromIndex (int index) noexcept;        // 0..319 -> slot code
        static int  indexFromSlot (int slot) noexcept;         // slot code -> 0..319

        // ---- browsing -------------------------------------------------------------
        void refresh();
        const juce::Array<Entry>& getEntries() const noexcept { return entries; }
        int  findUserEntry (int slot) const;
        juce::String getUserSlotName (int slot) const;          // empty if free
        int  firstFreeUserSlot() const;                         // 0 if memory is full
        int  getNumUserPresets() const;

        // ---- loading ---------------------------------------------------------------
        void load (int index);
        void loadNext()     { if (! entries.isEmpty()) load ((current + 1) % entries.size()); }
        void loadPrevious() { if (! entries.isEmpty()) load ((current - 1 + entries.size()) % entries.size()); }
        void applySnapshot (const ParamSnapshot& s);
        ParamSnapshot readCurrentValues() const;

        // ---- writing (all return a Result with a readable error) --------------------
        juce::Result saveUser (const juce::String& name, int slot, bool allowOverwrite);
        juce::Result renameUser (int index, const juce::String& newName);
        juce::Result moveUser (int index, int newSlot, bool allowOverwrite);
        juce::Result deleteUser (int index);

        // ---- current preset ---------------------------------------------------------
        int  getCurrentIndex() const noexcept { return current; }
        int  getCurrentUserSlot() const;
        juce::String getCurrentNumber() const;
        juce::String getCurrentName() const;                    // thread-safe
        void setCurrentName (const juce::String& n);

        // ---- storage location ---------------------------------------------------------
        static juce::File getUserDirectory();
        static void overrideUserDirectory (const juce::File& dir);   // tests only
        static int  migrateLegacyPresets (const juce::File& from, const juce::File& to);   // copies, never deletes

    private:
        juce::Result writePresetFile (const juce::File& file, const juce::String& name, int slot, const ParamSnapshot& values);
        static ParamSnapshot readPresetFile (const juce::File& file, juce::String* nameOut = nullptr, int* slotOut = nullptr);
        juce::File fileFor (int slot, const juce::String& name) const;

        juce::AudioProcessorValueTreeState& apvts;
        juce::Array<Entry> entries;
        int current = 0;

        mutable juce::CriticalSection nameLock;
        juce::String currentName { "INIT" };
    };
}
