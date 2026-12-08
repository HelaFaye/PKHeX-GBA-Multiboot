// oracle dump <file.sav>: what PKHeX.Core reads from a Generation 3 save, as
// JSON. The editor's tests compare it with what the editor wrote.
using System.Text.Json;
using PKHeX.Core;

if (args.Length < 2 || (args[0] != "legal" && args.Length > 3) || (args[0] != "dump" && args[0] != "pk3" && args[0] != "pk3file" && args[0] != "blank-e" && args[0] != "legal" && args[0] != "gen-legal")) {
    Console.Error.WriteLine("oracle dump <file.sav> [E] | oracle pk3 <file.pk3> | oracle pk3file <file.pk3> | oracle blank-e <out.sav> | oracle legal <file.pk3>... | oracle gen-legal <dir>");
    return 2;
}
if (args[0] == "blank-e") {
    // a new Emerald save as PKHeX makes one: the base the save editors' tests edit
    // PKHeX's own blank save has no sector footers yet: lay slot 0 out as the
    // game would (sections 0..13 in order, the signature, save count 1), open
    // it as Emerald, and let PKHeX write it (with its checksums)
    var raw = new byte[0x20000];
    for (int k = 0; k < 14; k++) {
        var sector = raw.AsSpan(k * 0x1000, 0x1000);
        System.Buffers.Binary.BinaryPrimitives.WriteUInt16LittleEndian(sector[0xFF4..], (ushort)k);
        System.Buffers.Binary.BinaryPrimitives.WriteUInt32LittleEndian(sector[0xFF8..], 0x08012025);
        System.Buffers.Binary.BinaryPrimitives.WriteUInt32LittleEndian(sector[0xFFC..], 1);
    }
    raw[6] = raw[7] = 0xFF;   // the name's tail: PKHeX reads zeros there as a Japanese save
    var blank = new SAV3E(raw);
    blank.OT = "BLANK";
    blank.Gender = 1;
    blank.TID16 = 12345;
    blank.SID16 = 54321;
    blank.Money = 3000;
    File.WriteAllBytes(args[1], blank.Write().ToArray());
    return 0;
}
if (args[0] == "gen-legal") {
    // for each species, up to two Pokemon PKHeX's encounter generator makes for
    // Emerald and its own legality check passes, encrypted as a box holds them
    var tr = new SimpleTrainerInfo(GameVersion.E) { OT = "ASH", TID16 = 12345, SID16 = 54321 };
    int written = 0;
    for (ushort sp = 1; sp <= 386; sp++) {
        var template = new PK3 { Species = sp };
        int k = 0;
        foreach (var enc in EncounterMovesetGenerator.GenerateEncounters(template, tr, ReadOnlyMemory<ushort>.Empty, GameVersion.E)) {
            if (k >= 2) break;
            if (enc.ConvertToPKM(tr) is not PK3 pk) continue;
            if (!new LegalityAnalysis(pk).Valid) continue;
            var enc80 = new byte[80]; pk.WriteEncryptedDataStored(enc80);
            File.WriteAllBytes(Path.Combine(args[1], $"gen_{sp:000}_{k}.pk3"), enc80);
            k++; written++;
        }
    }
    Console.WriteLine(written);
    return 0;
}
if (args[0] == "legal") {
    // PKHeX's legality verdict on each record (encrypted, as a save holds it): valid,
    // and every failing check as "Identifier:Code", with its report for a reader
    var verdicts = args.Skip(1).Select(path => {
        var raw = File.ReadAllBytes(path);
        PokeCrypto.Decrypt3(raw);
        var la = new LegalityAnalysis(new PK3(raw));
        var bad = la.Results.Where(r => !r.Valid).Select(r => $"{r.Identifier}:{r.Result}").ToList();
        for (int i = 0; i < la.Info.Moves.Length; i++)
            if (!la.Info.Moves[i].Valid) bad.Add($"Move{i + 1}:{la.Info.Moves[i].Info.Method}");
        return new { file = Path.GetFileName(path), valid = la.Valid, checksum_ok = new PK3(raw).ChecksumValid, issues = bad, report = la.Report() };
    }).ToArray();
    Console.WriteLine(JsonSerializer.Serialize(verdicts));
    return 0;
}
if (args[0] == "pk3") {
    // one record, encrypted as a save holds it (80 bytes, or 100 for the party)
    var raw = File.ReadAllBytes(args[1]);
    PokeCrypto.Decrypt3(raw);
    var pk = new PK3(raw);
    Console.WriteLine(JsonSerializer.Serialize(Mon(pk)));
    return 0;
}
if (args[0] == "pk3file") {
    // a .pk3 file as PKHeX opens one (EntityFormat.GetFromBytes), and whether
    // PKHeX would write the same bytes back (its Save as .pk3:
    // WriteDecryptedDataParty, 100 bytes)
    var raw = File.ReadAllBytes(args[1]);
    if (EntityFormat.GetFromBytes(raw.ToArray()) is not PK3 pk) { Console.Error.WriteLine("PKHeX does not open it as a PK3"); return 1; }
    var mon = Mon(pk);
    var ok = pk.ChecksumValid;
    var back = new byte[pk.SIZE_PARTY];
    pk.WriteDecryptedDataParty(back);     // RefreshChecksum: it clears the bad-egg flag
    Console.WriteLine(JsonSerializer.Serialize(new { mon, checksum_ok = ok, same_as_pkhex_export = back.AsSpan().SequenceEqual(raw) }));
    return 0;
}
// "E" says it is Emerald: a nearly blank save gives PKHeX's detection nothing to go on
var sav = args.Length == 3 && args[2] == "E" ? new SAV3E(File.ReadAllBytes(args[1]))
                                             : SaveUtil.GetSaveFile(File.ReadAllBytes(args[1]));
if (sav is not SAV3 s3) { Console.Error.WriteLine("not a Generation 3 save"); return 1; }

static object Mon(PK3 p) => new {
    species = p.Species, nickname = p.Nickname, is_nicknamed = p.IsNicknamed, egg = p.IsEgg,
    level = p.CurrentLevel, exp = p.EXP, item = p.HeldItem, pid = p.PID, tid = p.TID16, sid = p.SID16,
    ot = p.OriginalTrainerName, ot_gender = p.OriginalTrainerGender, nature = (int)p.Nature, ability_bit = p.AbilityBit,
    friendship = p.OriginalTrainerFriendship, pokerus_strain = p.PokerusStrain, pokerus_days = p.PokerusDays,
    met_location = p.MetLocation, met_level = p.MetLevel, version = (int)p.Version, ball = p.Ball,
    fateful = p.FatefulEncounter, language = (int)p.Language, markings = p.MarkingValue,
    moves = new[] { p.Move1, p.Move2, p.Move3, p.Move4 },
    pp = new[] { p.Move1_PP, p.Move2_PP, p.Move3_PP, p.Move4_PP },
    pp_ups = new[] { p.Move1_PPUps, p.Move2_PPUps, p.Move3_PPUps, p.Move4_PPUps },
    ivs = new[] { p.IV_HP, p.IV_ATK, p.IV_DEF, p.IV_SPE, p.IV_SPA, p.IV_SPD },
    evs = new[] { p.EV_HP, p.EV_ATK, p.EV_DEF, p.EV_SPE, p.EV_SPA, p.EV_SPD },
    contest = new int[] { p.ContestCool, p.ContestBeauty, p.ContestCute, p.ContestSmart, p.ContestTough, p.ContestSheen },
    ribbon_count = p.RibbonCount, shiny = p.IsShiny,
    stats = new[] { p.Stat_HPMax, p.Stat_ATK, p.Stat_DEF, p.Stat_SPE, p.Stat_SPA, p.Stat_SPD }, hp = p.Stat_HPCurrent,
    checksum_ok = p.ChecksumValid, legal = new LegalityAnalysis(p).Valid,
    // byte arrays would be written as base64: every array here is int
    // the rest of the record, for the field table's test
    tid_raw = p.TID16, sid_raw = p.SID16, flag_bad_egg = p.FlagIsBadEgg, flag_has_species = p.FlagHasSpecies,
    flag_egg = p.FlagIsEgg, sanity = p.Sanity, species_internal = p.SpeciesInternal,
    ribbons_contest = new int[] { p.RibbonCountG3Cool, p.RibbonCountG3Beauty, p.RibbonCountG3Cute, p.RibbonCountG3Smart, p.RibbonCountG3Tough },
    ribbons = new[] { p.RibbonChampionG3, p.RibbonWinning, p.RibbonVictory, p.RibbonArtist, p.RibbonEffort,
        p.RibbonChampionBattle, p.RibbonChampionRegional, p.RibbonChampionNational, p.RibbonCountry, p.RibbonNational,
        p.RibbonEarth, p.RibbonWorld },
    ribbons_unused = new[] { p.Unused1, p.Unused2, p.Unused3, p.Unused4 },
    status = p.Status_Condition, stat_level = p.Stat_Level, mail_id = p.HeldMailID,
    is_egg_iv = ((p.IV32 >> 30) & 1) == 1,
    // what PKHeX itself works out: the stats for the level, and each move's full PP
    calc_stats = CalcStats(p), full_pp = new[] { p.GetMovePP(p.Move1, p.Move1_PPUps), p.GetMovePP(p.Move2, p.Move2_PPUps),
        p.GetMovePP(p.Move3, p.Move3_PPUps), p.GetMovePP(p.Move4, p.Move4_PPUps) },
};

var party = s3.PartyData.Select(p => Mon((PK3)p)).ToArray();
// every slot of every box, empty ones too, so a change anywhere shows
var boxes = new List<object>();
for (int b = 0; b < s3.BoxCount; b++)
    for (int k = 0; k < s3.BoxSlotCount; k++)
        boxes.Add(new { box = b, slot = k, mon = Mon((PK3)s3.GetBoxSlotAtIndex(b, k)) });
var pouches = s3.Inventory.Pouches.Select(x => new {
    type = x.Type.ToString(), items = x.Items.Where(i => i.Index != 0).Select(i => new[] { i.Index, i.Count }).ToArray() }).ToArray();
var json = new {
    game = s3.Version.ToString(), checksums_ok = s3.ChecksumsValid,
    trainer = new { name = s3.OT, gender = s3.Gender, tid = s3.TID16, sid = s3.SID16, money = s3.Money, coins = s3.Coin,
        hours = s3.PlayedHours, minutes = s3.PlayedMinutes, seconds = s3.PlayedSeconds },
    emerald = s3 is SAV3E e ? new {
        bp = e.SmallBlock.BP, bp_earned = e.SmallBlock.BPEarned, berry_powder = e.SmallBlock.BerryPowder,
        frames = (int)e.SmallBlock.PlayedFrames, registered_item = (int)e.LargeBlock.RegisteredItem,
        button_mode = (int)e.SmallBlock.OptionsButtonMode, security_key = e.SmallBlock.SecurityKey,
        roamer = new { species = new Roamer3(e.LargeBlock).Species, active = new Roamer3(e.LargeBlock).IsActive,
            level = (int)new Roamer3(e.LargeBlock).CurrentLevel, hp = (int)new Roamer3(e.LargeBlock).HP_Current,
            pid = new Roamer3(e.LargeBlock).PID, iv32 = new Roamer3(e.LargeBlock).IV32 },
        clock = new[] { e.SmallBlock.ClockInitial.Day, e.SmallBlock.ClockInitial.Hour, e.SmallBlock.ClockInitial.Minute,
            e.SmallBlock.ClockInitial.Second, e.SmallBlock.ClockElapsed.Day, e.SmallBlock.ClockElapsed.Hour,
            e.SmallBlock.ClockElapsed.Minute, e.SmallBlock.ClockElapsed.Second },
        daycare_exp = new[] { e.GetDaycareEXP(0), e.GetDaycareEXP(1) },
        daycare_seed = ((IDaycareRandomState<uint>)e).Seed,
        daycare = Enumerable.Range(0, 2).Select(i => {
            var raw = e.GetDaycareSlot(i).Span[..80].ToArray();
            PokeCrypto.Decrypt3(raw);
            var pk = new PK3(raw);
            return new { species = pk.Species, nickname = pk.Nickname, exp = pk.EXP, checksum_ok = pk.ChecksumValid };
        }).ToArray(),
        pokeblocks = Enumerable.Range(0, 40).Select(i => e.LargeBlock.PokeBlocks.Blocks[i])
            .Select(b => new int[] { (int)b.Color, b.Spicy, b.Dry, b.Sweet, b.Bitter, b.Sour, b.Feel }).ToArray(),
        swarm = new int[] { e.LargeBlock.Swarm.Gen3Species, e.LargeBlock.Swarm.MapNum, e.LargeBlock.Swarm.MapGroup,
            e.LargeBlock.Swarm.Level, e.LargeBlock.Swarm.Move1, e.LargeBlock.Swarm.Move2, e.LargeBlock.Swarm.Move3,
            e.LargeBlock.Swarm.Move4, e.LargeBlock.Swarm.EncounterProbability, e.LargeBlock.Swarm.DaysLeft },
        gift_ribbons = e.LargeBlock.GiftRibbons.ToArray().Select(b => (int)b).ToArray(),
        mail = Enumerable.Range(0, 16).Select(i => e.LargeBlock.GetMail(i)).Select(m => new {
            words = Enumerable.Range(0, 9).Select(w => (int)m.GetMessage(w / 3, w % 3)).ToArray(),
            author = m.AuthorName, tid = (int)m.AuthorTID, sid = (int)m.AuthorSID, species = (int)m.AppearPKM,
            type = m.MailType }).ToArray(),
        frontier = GetFrontier(e),
        // Mystery Gift: PKHeX's checksum verdicts, its own reading of the fields it has, and the raw bytes
        wonder_news = new { ok = e.LargeBlock.GetWonderNews(e.Japanese).IsChecksumValid(),
            id = (int)e.LargeBlock.GetWonderNews(e.Japanese).NewsID, title = e.LargeBlock.GetWonderNews(e.Japanese).Title,
            raw = e.LargeBlock.GetWonderNews(e.Japanese).Data.ToArray().Select(b => (int)b).ToArray() },
        wonder_card = new { ok = e.LargeBlock.GetWonderCard(e.Japanese).IsChecksumValid(),
            id = (int)e.LargeBlock.GetWonderCard(e.Japanese).CardID, title = e.LargeBlock.GetWonderCard(e.Japanese).Title,
            raw = e.LargeBlock.GetWonderCard(e.Japanese).Data.ToArray().Select(b => (int)b).ToArray() },
        wonder_card_extra = new { ok = e.LargeBlock.GetWonderCardExtra(e.Japanese).IsChecksumValid(),
            wins = (int)e.LargeBlock.GetWonderCardExtra(e.Japanese).Wins, losses = (int)e.LargeBlock.GetWonderCardExtra(e.Japanese).Losses,
            trades = (int)e.LargeBlock.GetWonderCardExtra(e.Japanese).Trades,
            raw = e.LargeBlock.GetWonderCardExtra(e.Japanese).Data.ToArray().Select(b => (int)b).ToArray() },
        mixing_gift = new { ok = e.LargeBlock.RecordMixingGift.IsChecksumValid(), max = (int)e.LargeBlock.RecordMixingGift.Max,
            count = (int)e.LargeBlock.RecordMixingGift.Count, item = (int)e.LargeBlock.RecordMixingGift.Item },
        eberry = new { name = e.EBerryName, enigma = e.IsEBerryEngima, raw = e.LargeBlock.EReaderBerry.ToArray().Select(b => (int)b).ToArray() },
        records = Enumerable.Range(0, 64).Select(i => (long)e.GetRecord(i)).ToArray(),
        trainer_hill = Enumerable.Range(0, 4).Select(i => (long)e.LargeBlock.GetTrainerHillRecord((TrainerHillMode3E)i)).ToArray(),
        blender_rpm = Enumerable.Range(0, 3).Select(i => (int)e.LargeBlock.GetBerryBlenderRPMRecord(i)).ToArray(),
        trendy = Enumerable.Range(0, 33).Where(i => e.LargeBlock.GetTrendyWordUnlocked((TrendyWord3E)i)).ToArray(),
        decorations = GetDecorations(e),
        paintings = Enumerable.Range(0, 5).Select(i => e.LargeBlock.GetPainting(i, e.Japanese)).Select(p => new {
            species = (int)p.Species, nickname = p.Nickname, ot = p.OT, caption = (int)p.Caption,
            pid = (long)p.PID, tid = (int)p.TID, sid = (int)p.SID }).ToArray(),
        // every Hall of Fame member with a species: [entry, member, species, level, pid, tid, sid] + nickname
        hof = HallFame3Entry.GetEntries(e).SelectMany((en, i) => en.Team.Select((m, j) => (i, j, m)))
            .Where(x => x.m.Species != 0)
            .Select(x => new { at = new long[] { x.i, x.j, x.m.Species, x.m.Level, x.m.PID, x.m.TID16, x.m.SID16 },
                nickname = x.m.Nickname }).ToArray(),
        flags_set = Enumerable.Range(0, e.LargeBlock.EventFlagCount).Where(e.LargeBlock.GetEventFlag).ToArray(),
        vars_set = Enumerable.Range(0, e.LargeBlock.EventWorkCount).Where(i => e.LargeBlock.GetWork(i) != 0)
            .Select(i => new[] { i, (int)e.LargeBlock.GetWork(i) }).ToArray(),
    } : null,
    box_names = Enumerable.Range(0, s3.BoxCount).Select(s3.GetBoxName).ToArray(),
    box_wallpapers = Enumerable.Range(0, s3.BoxCount).Select(s3.GetBoxWallpaper).ToArray(),
    current_box = s3.CurrentBox,
    // the species themselves, not counts: two dexes with equal counts can differ
    dex_seen = Enumerable.Range(1, s3.MaxSpeciesID).Where(i => s3.GetSeen((ushort)i)).ToArray(),
    dex_caught = Enumerable.Range(1, s3.MaxSpeciesID).Where(i => s3.GetCaught((ushort)i)).ToArray(),
    party, boxes, pouches,
};
Console.WriteLine(JsonSerializer.Serialize(json, new JsonSerializerOptions { WriteIndented = true }));
return 0;

// the 150 decorations owned, in PKHeX's category order
static int[] GetDecorations(SAV3E e)
{
    var d = e.LargeBlock.Decorations;
    var all = new System.Collections.Generic.List<int>();
    foreach (var x in d.Desk) all.Add((int)x);
    foreach (var x in d.Chair) all.Add((int)x);
    foreach (var x in d.Plant) all.Add((int)x);
    foreach (var x in d.Ornament) all.Add((int)x);
    foreach (var x in d.Mat) all.Add((int)x);
    foreach (var x in d.Poster) all.Add((int)x);
    foreach (var x in d.Doll) all.Add((int)x);
    foreach (var x in d.Cushion) all.Add((int)x);
    return all.ToArray();
}

// every valid Frontier record, as [facility, mode, record, stat, value]
static int[][] GetFrontier(SAV3E e)
{
    var list = new List<int[]>();
    var bf = e.SmallBlock.BattleFrontier;
    for (int f = 0; f < 7; f++)
    {
        var fac = (BattleFrontierFacility3)f;
        foreach (var st in BattleFrontier3.GetValidStats(fac))
            for (int m = 0; m < BattleFrontier3.GetModeCount(fac); m++)
                for (int r = 0; r < 2; r++)
                    list.Add(new[] { f, m, r, (int)st, (int)bf.GetStat(fac, (BattleFrontierBattleMode3)m, (BattleFrontierRecordType3)r, st) });
    }
    return list.ToArray();
}

static int[] CalcStats(PK3 p)
{
    var st = new ushort[6];
    if (p.Species != 0)
        p.LoadStats(p.PersonalInfo, st);
    return st.Select(x => (int)x).ToArray();
}
