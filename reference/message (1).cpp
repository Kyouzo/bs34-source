// =====================================================================
// CHARACTER SKIN CHANGER HELPERS
// =====================================================================

struct CharSkinEntry { std::string name; unsigned long long id; };
struct CharEntry     { std::string name; unsigned long long hero_id; std::vector<CharSkinEntry> skins; };

// Full character + skin roster (Global version IDs)
static std::vector<CharEntry> g_Characters = {
    { "ETHAN", 101, {
        { "Cyberhunter", 3000010000ULL },
        { "Codebreaker", 3000010100ULL },
        { "Tsunami", 3000010101ULL },
        { "GILDED", 3000010102ULL },
        { "8-Bit", 3000010103ULL },
        { "Darkwalker", 3000010104ULL },
        { "Enforcer (Red)", 3000010105ULL },
        { "Attack on Titan", 3000010106ULL },
        { "Scout Regiment - Eren", 3000010107ULL },
        { "Alien Walker", 3000010108ULL },
        { "Scout Regiment - Eren", 3000010109ULL },
        { "Alien Walker", 3000010111ULL },
        { "Alien Walker", 3000010112ULL },
        { "Scout Regiment - Eren", 3000010113ULL },
        { "Ash", 3000010114ULL },
        { "Elite", 3000010115ULL },
        { "Fashion Arcade", 3001010020ULL },
        { "EVA-01", 3001010021ULL },
        { "EVA-01", 3001010022ULL },
        { "BIT STRIKE", 3001010024ULL },
        { "Thug", 3001010026ULL },
        { "Byakuya Kuchiki", 3001010028ULL },
        { "Pulse", 3001010029ULL },
        { "EVA-01", 3001010030ULL },
        { "Raid Mask", 3001010032ULL },
        { "Space Hacker", 3001010035ULL },
        { "ETHAN Pumpkin Head", 3100000010ULL },
        { "ETHAN Cowboy Hat", 3100000210ULL }
    }},
    { "JET", 102, {
        { "Cosmonaut", 3000010040ULL },
        { "Flameborne", 3000010110ULL },
        { "Beryl", 3001020002ULL },
        { "Alert", 3001020004ULL },
        { "Navy", 3001020005ULL },
        { "Scarlet", 3001020006ULL },
        { "Oni Samurai", 3001020007ULL },
        { "8-Bit", 3001020008ULL },
        { "Frostbane", 3001020009ULL },
        { "Blackout Bomber", 3001020011ULL },
        { "Burnt Crimson", 3001020012ULL },
        { "Elite", 3001020013ULL },
        { "BIT STRIKE", 3001020016ULL },
        { "Depleted Uranium", 3001020017ULL },
        { "Comet", 3001020018ULL },
        { "Comet", 3001020019ULL },
        { "Comet", 3001020020ULL },
        { "Pumpkin Head", 3100000020ULL },
        { "JET Cowboy Hat", 3100000220ULL },
        { "Day of the Dead Skin", 3110000225ULL }
    }},
    { "NOVA", 103, {
        { "Bounty Hunter", 3001030001ULL },
        { "Dark Violet", 3001030002ULL },
        { "8-Bit", 3001030003ULL },
        { "Scarlet Queen", 3001030004ULL },
        { "Azure Frost", 3001030005ULL },
        { "Prism", 3001030006ULL },
        { "Orange Yellow", 3001030007ULL },
        { "Enforcer (Green)", 3001030008ULL },
        { "Explosive Dancer", 3001030009ULL },
        { "Elite", 3001030010ULL },
        { "Nightmare", 3001030011ULL },
        { "Nightmare", 3001030012ULL },
        { "Nightmare", 3001030013ULL },
        { "Red Array", 3001030015ULL },
        { "BIT STRIKE", 3001030016ULL },
        { "Rebel Vogue", 3001030019ULL },
        { "Red Crystal", 3001030020ULL },
        { "Thorn Rose", 3001030021ULL },
        { "Crimson Impact", 3001030023ULL },
        { "Pumpkin Head", 3100000030ULL },
        { "NOVA Cowboy Hat", 3100000230ULL }
    }},
    { "VAL", 104, {
        { "S.W.A.T", 3000010050ULL },
        { "Ruby Blossom", 3001040001ULL },
        { "8-Bit", 3001040002ULL },
        { "Survival Game Participant", 3001040003ULL },
        { "Ruby", 3001040005ULL },
        { "Dark Violet", 3001040007ULL },
        { "Elite", 3001040008ULL },
        { "BIT STRIKE", 3001040011ULL },
        { "Sakura Pink", 3001040013ULL },
        { "Pumpkin Head", 3100000040ULL },
        { "Day of the Dead Skin", 3110000229ULL },
        { "Holiday", 3110000350ULL },
        { "VAL Cowboy Hat", 3110000240ULL }
    }},
    { "HANK", 105, {
        { "Beach Party", 3000010501ULL },
        { "Mist", 3001050001ULL },
        { "Scarlet Glow", 3001050002ULL },
        { "8-Bit", 3001050003ULL },
        { "Snowfield Hunter", 3001050004ULL },
        { "Golden Killer", 3001050005ULL },
        { "Platinum", 3001050006ULL },
        { "Black Gold", 3001050007ULL },
        { "Cowboy", 3001050008ULL },
        { "Elite", 3001050009ULL },
        { "BIT STRIKE", 3001050012ULL },
        { "Sakura Purple", 3001050014ULL },
        { "Thug Boss", 3001050015ULL },
        { "Tricky Smile", 3001050018ULL },
        { "Corsair", 3001050020ULL },
        { "Pumpkin Head", 3100000050ULL },
        { "HANK Cowboy Hat", 3100000250ULL }
    }},
    { "SPIKE", 106, {
        { "8-Bit", 3001060001ULL },
        { "Elite", 3001060002ULL },
        { "BIT STRIKE", 3001060004ULL },
        { "Pirate", 3001060006ULL },
        { "Twilight Baron", 3001060007ULL },
        { "Splash", 3001060009ULL },
        { "Toshiro Hitsugaya", 3001060010ULL },
        { "Pumpkin Head", 3100000060ULL },
        { "SPIKE Cowboy Hat", 3100000260ULL }
    }},
    { "E.M.T.", 107, {
        { "8-Bit", 3001070001ULL },
        { "Elite", 3001070002ULL },
        { "Rei Skin", 3001070003ULL },
        { "Frost Fighter", 3001070004ULL },
        { "Rei Skin", 3001070005ULL },
        { "BIT STRIKE", 3001070006ULL },
        { "Ghost Lady", 3001070009ULL },
        { "Pumpkin Head", 3100000070ULL },
        { "E.M.T. Cowboy Hat", 3100000270ULL }
    }},
    { "KRAKEN", 108, {
        { "8-Bit", 3001080001ULL },
        { "Alloy Mecha", 3001080003ULL },
        { "Elite", 3001080004ULL },
        { "BIT STRIKE", 3001080006ULL },
        { "8-Bit Enforcer", 3001080007ULL },
        { "Void Cloak", 3001080010ULL },
        { "Void Cloak", 3001080011ULL },
        { "Void Cloak", 3001080012ULL },
        { "Purple Lightning", 3001080014ULL },
        { "Crimson Impact", 3001080015ULL },
        { "Pumpkin Head", 3100000080ULL },
        { "KRAKEN Cowboy Hat", 3100000280ULL }
    }},
    { "RAN", 110, {
        { "Rave", 3000010020ULL },
        { "Black & Gold", 3000020010ULL },
        { "Elite", 3000020011ULL },
        { "Maiden of Nightfall", 3000020012ULL },
        { "Rosy", 3001100001ULL },
        { "Wintry", 3001100002ULL },
        { "Swift", 3001100003ULL },
        { "8-Bit", 3001100004ULL },
        { "CRANEBRUSH", 3001100005ULL },
        { "Scout Regiment - Mikasa", 3001100006ULL },
        { "Scout Regiment - Mikasa", 3001100007ULL },
        { "Autumn Yellow", 3001100008ULL },
        { "Frostblaze", 3001100009ULL },
        { "Scout Regiment - Mikasa", 3001100010ULL },
        { "BIT STRIKE", 3001100016ULL },
        { "Rukia Kuchiki", 3001100018ULL },
        { "Crimson Heart", 3001100019ULL },
        { "Deer Spirit", 3001100021ULL },
        { "Rukia Kuchiki", 3001100025ULL },
        { "Pumpkin Head", 3100000110ULL },
        { "RAN Cowboy Hat", 3100000300ULL },
        { "Thug", 3110000110ULL },
        { "Day of the Dead Skin", 3110000239ULL }
    }},
    { "NACHO", 111, {
        { "EDM", 3000010030ULL },
        { "Elegant", 3001110001ULL },
        { "Leaf Green", 3001110002ULL },
        { "Fiery Red", 3001110003ULL },
        { "Ocean Blue", 3001110004ULL },
        { "8-Bit", 3001110005ULL },
        { "Tio Blood", 3001110006ULL },
        { "Enforcer (Purple)", 3001110007ULL },
        { "Burnt Crimson", 3001110008ULL },
        { "Elite", 3001110009ULL },
        { "BIT STRIKE", 3001110012ULL },
        { "Pumpkin Head", 3100000120ULL },
        { "NACHO Cowboy Hat", 3100000310ULL },
        { "Thug", 3110000120ULL },
        { "Day of the Dead Skin", 3110000240ULL }
    }},
    { "BLAST", 112, {
        { "LAVA", 3000020000ULL },
        { "8-Bit", 3000020001ULL },
        { "OUTCAST", 3000020002ULL },
        { "Platinum", 3000020003ULL },
        { "Elite", 3000020004ULL },
        { "BIT STRIKE", 3001120008ULL },
        { "CHAINZ", 3001120010ULL },
        { "Pumpkin Head", 3100000100ULL },
        { "BLAST Cowboy Hat", 3100000290ULL },
        { "Thug", 3110000100ULL }
    }},
    { "ZERO", 113, {
        { "Agent Zero", 3000010010ULL },
        { "Kintsugi", 3000020020ULL },
        { "Dripped Out", 3001130001ULL },
        { "Scarlet", 3001130002ULL },
        { "Autumn", 3001130003ULL },
        { "Oni Samurai", 3001130004ULL },
        { "8-Bit", 3001130005ULL },
        { "Bloodstained", 3001130006ULL },
        { "Scout Regiment - Levi", 3001130007ULL },
        { "Scout Regiment - Levi", 3001130008ULL },
        { "Scout Regiment - Levi", 3001130009ULL },
        { "Thunder", 3001130010ULL },
        { "Violet Mist", 3001130011ULL },
        { "Elite", 3001130012ULL },
        { "Nullifier", 3001130013ULL },
        { "Burnt Crimson", 3001130014ULL },
        { "Odashadow", 3001130020ULL },
        { "Odashadow", 3001130021ULL },
        { "Odashadow", 3001130022ULL },
        { "Ichigo Kurosaki", 3001130024ULL },
        { "Haze Blaze", 3001130026ULL },
        { "Ichigo Kurosaki", 3001130027ULL },
        { "Nullblade", 3001130028ULL },
        { "BIT STRIKE", 3001220002ULL },
        { "Pumpkin Head", 3100000130ULL },
        { "ZERO Cowboy Hat", 3100000320ULL },
        { "Thug", 3110000130ULL }
    }},
    { "VOLT", 114, {
        { "Duskreaper", 3000010080ULL },
        { "Overlord", 3000010090ULL },
        { "Business Suit", 3001140001ULL },
        { "Navy", 3001140002ULL },
        { "Scarlet Count", 3001140003ULL },
        { "8-Bit", 3001140004ULL },
        { "Tycoon", 3001140005ULL },
        { "Platinum", 3001140006ULL },
        { "Armored Titan", 3001140008ULL },
        { "DeathClaw", 3001140010ULL },
        { "Elite", 3001140011ULL },
        { "DeathClaw", 3001140012ULL },
        { "DeathClaw", 3001140013ULL },
        { "Burnt Crimson", 3001140015ULL },
        { "BIT STRIKE", 3001140017ULL },
        { "Thug", 3001140019ULL },
        { "Halloween Nightmare", 3001140030ULL },
        { "Ash Lord", 3001140032ULL },
        { "Pumpkin Head", 3100000140ULL },
        { "VOLT Cowboy Hat", 3100000330ULL }
    }},
    { "EMMA", 115, {
        { "Nyan", 3000010060ULL },
        { "Ebony", 3000010070ULL },
        { "Scarlet", 3001150001ULL },
        { "Leopard", 3001150002ULL },
        { "Hexa", 3001150003ULL },
        { "8-Bit", 3001150004ULL },
        { "Snowstorm", 3001150005ULL },
        { "Ghost", 3001150006ULL },
        { "Enforcer (Yellow)", 3001150007ULL },
        { "Platinum", 3001150008ULL },
        { "ENERGY BLOOM", 3001150009ULL },
        { "BEAR PAJAMAS", 3001150010ULL },
        { "Elite", 3001150011ULL },
        { "BIT STRIKE", 3001150015ULL },
        { "Thug", 3001150017ULL },
        { "Pulse", 3001150019ULL },
        { "Crimson Curse", 3001150020ULL },
        { "Elizabeth", 3001150032ULL },
        { "Royal", 3001150033ULL },
        { "Elizabeth (Goddess)", 3001150034ULL },
        { "Shy Face", 3001150035ULL },
        { "Royal", 3001150036ULL },
        { "Royal", 3001150038ULL },
        { "Starship", 3001150039ULL },
        { "Luxie", 3001150041ULL },
        { "Luxie", 3001150042ULL },
        { "Luxie", 3001150043ULL },
        { "Elizabeth (Goddess)", 3001150045ULL },
        { "Elizabeth (Goddess)", 3001150046ULL },
        { "Elizabeth", 3001150047ULL },
        { "Pumpkin Head", 3100000150ULL },
        { "EMMA Cowboy Hat", 3100000340ULL },
        { "Day of the Dead Skin", 3110000226ULL }
    }},
    { "KAINDA", 116, {
        { "Ranger", 3001160001ULL },
        { "Amber", 3001160002ULL },
        { "8-Bit", 3001160003ULL },
        { "Icy Edge", 3001160004ULL },
        { "Elite", 3001160005ULL },
        { "Yellow Array", 3001160007ULL },
        { "BIT STRIKE", 3001160008ULL },
        { "Apex Runner", 3001160011ULL },
        { "Neon Edge", 3001160012ULL },
        { "Fallout Gear", 30011600010ULL },
        { "Pumpkin Head", 3100000160ULL },
        { "KAINDA Cowboy Hat", 3100000350ULL },
        { "Thug", 3110000160ULL },
        { "Day of the Dead Skin", 3110000228ULL }
    }},
    { "KATYA", 117, {
        { "Asuka", 3001170001ULL },
        { "Geisha Gear", 3001170002ULL },
        { "EVA-02", 3001170003ULL },
        { "Elite", 3001170004ULL },
        { "VEXX", 3001170005ULL },
        { "Crimson Heart", 3001170006ULL },
        { "Asuka", 3001170007ULL },
        { "Grafflux", 3001170009ULL },
        { "Day of the Dead Skin", 3110000230ULL }
    }},
    { "JACK", 119, {
        { "Elite", 3001190001ULL },
        { "BIT STRIKE", 3001190002ULL },
        { "Desert Guardian", 3001190004ULL },
        { "King of Gold", 3001190006ULL },
        { "Pirate", 3001190008ULL },
        { "Starship", 3001190009ULL },
        { "Cowboy Hat", 3100000360ULL },
        { "Day of the Dead Skin", 3110000233ULL }
    }},
    { "LUCIAN", 122, {
        { "Elite", 3001220001ULL },
        { "BIT STRIKE", 3001220003ULL },
        { "Depleted Uranium", 3001220004ULL },
        { "The Unshackled", 3001220006ULL },
        { "Winter Star", 3001220007ULL },
        { "Red Crystal", 3001220008ULL },
        { "Meliodas", 3001220010ULL },
        { "Meliodas (Demon)", 3001220011ULL },
        { "LUCIAN- 占位-梅利奥达斯-无剑版（入场用）", 3001220012ULL },
        { "Meliodas (Demon)", 3001220014ULL },
        { "Meliodas (Demon)", 3001220015ULL },
        { "Meliodas", 3001220016ULL },
        { "Thug", 3110000220ULL },
        { "Day of the Dead Skin", 3110000236ULL }
    }},
    { "ALONDRA", 124, {
        { "ALONDRA", 3001260010ULL },
        { "Neon Edge", 3001260011ULL }
    }}
};

void EnsureCharSkinIdxInit() {
    if (!g_CharSkinIdxInit) {
        g_CharSkinIdx.assign(g_Characters.size(), 0);
        g_CharSkinIdxInit = true;
    }
}

void SendCharSkin(int charIdx, int skinIdx) {
    if (!g_bPythonReady) return;
    if (charIdx < 0 || charIdx >= (int)g_Characters.size()) return;
    auto& ch = g_Characters[charIdx];
    if (skinIdx < 0 || skinIdx >= (int)ch.skins.size()) return;
    char buf[256];
    sprintf_s(buf,
        "try:\n"
        "    CharSkin_SetSkin(%llu, %llu)\n"
        "except: pass",
        ch.hero_id, ch.skins[skinIdx].id);
    QueuePyCommand(buf);
}

void SendCharUnlockAll(bool enabled) {
    if (!g_bPythonReady) return;
    char buf[128];
    sprintf_s(buf,
        "try:\n"
        "    CharSkin_SetUnlockAll(%s)\n"
        "except: pass",
        enabled ? "True" : "False");
    QueuePyCommand(buf);
}

void SendCharForceRefresh() {
    if (!g_bPythonReady) return;
    QueuePyCommand("try:\n    CharSkin_ForceRefresh()\nexcept: pass");
}