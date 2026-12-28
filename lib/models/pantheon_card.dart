import 'package:flutter/material.dart';
import '../theme/vajra_theme.dart';

enum PantheonEra { apex, memorable, legacy }

enum CardRarity { rare, epic, legendary, mythic }

class EnginePersonality {
  final String archetype;
  final String signatureAbility;
  final String playstyleSummary;
  final int contemptCp;
  final double aggression;
  final double pawnPushBias;
  final int defaultMoveTimeMs;
  final int fallbackDepth;
  final String onMatchStart;
  final String onPlayerBlunder;
  final String onVajraStrike;
  final String onWin;

  const EnginePersonality({
    required this.archetype,
    required this.signatureAbility,
    required this.playstyleSummary,
    required this.contemptCp,
    required this.aggression,
    required this.pawnPushBias,
    required this.defaultMoveTimeMs,
    required this.fallbackDepth,
    required this.onMatchStart,
    required this.onPlayerBlunder,
    required this.onVajraStrike,
    required this.onWin,
  });
}

class PantheonCard {
  final String id;
  final String name;
  final String subtitle;
  final PantheonEra era;
  final CardRarity rarity;
  final String modelFile;
  final int openingStat;
  final int tacticsStat;
  final int promotionStat;
  final int endgameStat;
  final String labMetricBadge;
  final int unlockXpCost;
  final EnginePersonality personality;

  const PantheonCard({
    required this.id,
    required this.name,
    required this.subtitle,
    required this.era,
    required this.rarity,
    required this.modelFile,
    required this.openingStat,
    required this.tacticsStat,
    required this.promotionStat,
    required this.endgameStat,
    required this.labMetricBadge,
    required this.unlockXpCost,
    required this.personality,
  });

  int get powerRating => ((openingStat + tacticsStat + promotionStat + endgameStat) / 4).round();

  Color get accentColor {
    switch (rarity) {
      case CardRarity.rare:
        return VajraColors.steel;
      case CardRarity.epic:
        return VajraColors.amethyst;
      case CardRarity.legendary:
        return VajraColors.brass;
      case CardRarity.mythic:
        return VajraColors.brassLight;
    }
  }

  String get rarityLabel => rarity.name.toUpperCase();
}

class TacticalPuzzle {
  final String id;
  final String title;
  final String fen;
  final String solutionUci;
  final String hint;

  const TacticalPuzzle({
    required this.id,
    required this.title,
    required this.fen,
    required this.solutionUci,
    required this.hint,
  });
}

const List<TacticalPuzzle> dailyPuzzles = [
  TacticalPuzzle(
    id: 'p1',
    title: 'Back-Rank Thunder',
    fen: '6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1',
    solutionUci: 'd1d8',
    hint: 'Deliver mate on the 8th rank with the rook.',
  ),
  TacticalPuzzle(
    id: 'p2',
    title: 'Queen Kiss Mate',
    fen: '5rk1/5ppp/8/8/8/5Q2/5PPP/6K1 w - - 0 1',
    solutionUci: 'f3a8',
    hint: 'The back rank is undefended—strike the corner.',
  ),
  TacticalPuzzle(
    id: 'p3',
    title: 'Smothered Knight',
    fen: '6rk/5Npp/8/8/8/8/5PPP/6K1 w - - 0 1',
    solutionUci: 'f7h6',
    hint: 'Wait—check if a knight fork or mate exists; here Nh6 threatens Nf7#.',
  ),
  TacticalPuzzle(
    id: 'p4',
    title: 'Arabian Mate',
    fen: '7k/5R2/5N2/8/8/8/6PP/6K1 w - - 0 1',
    solutionUci: 'f7h7',
    hint: 'Rook and knight combine cleanly on h7.',
  ),
  TacticalPuzzle(
    id: 'p5',
    title: 'Diagonal Blade',
    fen: 'r4rk1/ppp2ppp/8/8/2B5/5Q2/PPP2PPP/R5K1 w - - 0 1',
    solutionUci: 'f3f7',
    hint: 'Target the pinned f7 pawn.',
  ),
];

const List<PantheonCard> curatedPantheonRoster = [
  PantheonCard(
    id: 'kodaanda_maha',
    name: 'Vajra Kodaanda-Maha',
    subtitle: 'Studio #1 Record · 60/25/15 Tri-Soup',
    era: PantheonEra.apex,
    rarity: CardRarity.legendary,
    modelFile: 'me1_nnue_soup_kodaanda_maha_1024hm_v6.bin',
    openingStat: 98,
    tacticsStat: 97,
    promotionStat: 93,
    endgameStat: 96,
    labMetricBadge: 'SF16 D8: 89.0/200 (44.5%, -38.4 Elo)',
    unlockXpCost: 0,
    personality: EnginePersonality(
      archetype: 'Supreme Tri-Bow',
      signatureAbility: 'Tri-Bow Resilience',
      playstyleSummary: 'Merges Dhanusha opening precision with Sthira defense and Mahastra grit.',
      contemptCp: 20,
      aggression: 1.18,
      pawnPushBias: 1.22,
      defaultMoveTimeMs: 320,
      fallbackDepth: 3,
      onMatchStart: 'Studio record holder ready. Bring your sharpest opening.',
      onPlayerBlunder: 'Kodaanda-Maha spots the crack immediately.',
      onVajraStrike: 'Kodaanda-Maha unleashes a decisive tactical strike.',
      onWin: '44.5% against Stockfish 16 Depth 8—and climbing.',
    ),
  ),
  PantheonCard(
    id: 'dhanusha',
    name: 'Vajra Dhanusha',
    subtitle: 'ME1NNUE6 Anchor · #1 Oracle',
    era: PantheonEra.apex,
    rarity: CardRarity.legendary,
    modelFile: 'me1_nnue_tx_dhanusha_1024hm_v6.bin',
    openingStat: 97,
    tacticsStat: 95,
    promotionStat: 91,
    endgameStat: 91,
    labMetricBadge: 'SF12 Overall 151.7 (#1) · 93.8% Sign',
    unlockXpCost: 0,
    personality: EnginePersonality(
      archetype: 'Celestial Bow',
      signatureAbility: 'Zero-Drift Arrow',
      playstyleSummary: 'Clean opening accuracy paired with clinical middlegame conversion.',
      contemptCp: 15,
      aggression: 1.12,
      pawnPushBias: 1.15,
      defaultMoveTimeMs: 280,
      fallbackDepth: 3,
      onMatchStart: 'Every move drawn like an arrow.',
      onPlayerBlunder: 'Precision punishes inaccuracy.',
      onVajraStrike: 'Dhanusha fires the sharpest line on the board.',
      onWin: 'Clean, balanced, clinical.',
    ),
  ),
  PantheonCard(
    id: 'indra',
    name: 'Vajra Indra',
    subtitle: 'Mythic Apex · Reserved for 50%+ SF16 D8',
    era: PantheonEra.apex,
    rarity: CardRarity.mythic,
    modelFile: 'me1_nnue_indra_1024hm_v6.bin',
    openingStat: 99,
    tacticsStat: 99,
    promotionStat: 99,
    endgameStat: 99,
    labMetricBadge: 'Mythic Goal: 100/200+ vs SF16 D8',
    unlockXpCost: 400,
    personality: EnginePersonality(
      archetype: 'Thunder Sovereign',
      signatureAbility: 'Vajra Tempest',
      playstyleSummary: 'The sovereign form of the Pantheon—relentless from move 1 to mate.',
      contemptCp: 30,
      aggression: 1.25,
      pawnPushBias: 1.30,
      defaultMoveTimeMs: 420,
      fallbackDepth: 3,
      onMatchStart: 'The storm is here. Play your best.',
      onPlayerBlunder: 'Lightning never misses an exposed king.',
      onVajraStrike: 'VAJRA INDRA STRIKES WITH FULL FORCE.',
      onWin: 'The Sovereign holds the crown.',
    ),
  ),
  PantheonCard(
    id: 'skanda',
    name: 'Vajra Skanda',
    subtitle: 'v35 S2 · #1 Promotion Oracle',
    era: PantheonEra.memorable,
    rarity: CardRarity.epic,
    modelFile: 'me1_nnue_v35_s2_1024hm_v6.bin',
    openingStat: 82,
    tacticsStat: 87,
    promotionStat: 98,
    endgameStat: 86,
    labMetricBadge: 'SF12 Promo MAE 253.2 (#1)',
    unlockXpCost: 0,
    personality: EnginePersonality(
      archetype: 'Promotion Hunter',
      signatureAbility: 'Seventh-Rank Surge',
      playstyleSummary: 'Races passed pawns relentlessly and punishes passive endgames.',
      contemptCp: 20,
      aggression: 1.10,
      pawnPushBias: 1.45,
      defaultMoveTimeMs: 240,
      fallbackDepth: 2,
      onMatchStart: 'Watch the pawns—one is becoming a Queen.',
      onPlayerBlunder: 'Ignoring the outside passer is fatal.',
      onVajraStrike: 'Skanda ignites the pawn race.',
      onWin: 'Every pawn is a Queen in waiting.',
    ),
  ),
  PantheonCard(
    id: 'sthira',
    name: 'Vajra Sthira',
    subtitle: 'v38 SWA · Endgame & Tactics',
    era: PantheonEra.memorable,
    rarity: CardRarity.epic,
    modelFile: 'me1_nnue_sangam_v7_sf19_swa_1024hm_v6.bin',
    openingStat: 86,
    tacticsStat: 97,
    promotionStat: 74,
    endgameStat: 98,
    labMetricBadge: 'SF12 End MAE 131.7 (#1)',
    unlockXpCost: 120,
    personality: EnginePersonality(
      archetype: 'Iron Counter-Puncher',
      signatureAbility: 'Aegis Counter',
      playstyleSummary: 'Absorbs pressure calmly, spots razor-sharp tactics, and crushes endgames.',
      contemptCp: 5,
      aggression: 1.15,
      pawnPushBias: 0.95,
      defaultMoveTimeMs: 260,
      fallbackDepth: 3,
      onMatchStart: 'Attack if you dare. My defense holds.',
      onPlayerBlunder: 'Counter-tactic found. The board just flipped.',
      onVajraStrike: 'Sthira uncovers the hidden refutation.',
      onWin: 'Endgame discipline decides everything.',
    ),
  ),
  PantheonCard(
    id: 'sangam_v6',
    name: 'Vajra Sangam v6',
    subtitle: 'Brawl #1 · 73.5% Win Rate',
    era: PantheonEra.memorable,
    rarity: CardRarity.epic,
    modelFile: 'me1_nnue_tx_sangam_v6_1024hm_v6.bin',
    openingStat: 91,
    tacticsStat: 93,
    promotionStat: 90,
    endgameStat: 90,
    labMetricBadge: 'SF16 D8: 77.5/200 (38.8%)',
    unlockXpCost: 180,
    personality: EnginePersonality(
      archetype: 'Brawl Veteran',
      signatureAbility: 'Arena Tempest',
      playstyleSummary: 'Battle-tested all-rounder built for sharp middlegame fights.',
      contemptCp: 25,
      aggression: 1.20,
      pawnPushBias: 1.12,
      defaultMoveTimeMs: 260,
      fallbackDepth: 3,
      onMatchStart: 'Battle-tested in the Pantheon Brawl.',
      onPlayerBlunder: 'That is the opening I wait for.',
      onVajraStrike: 'Sangam v6 seizes the initiative.',
      onWin: 'Still a legend of the arena.',
    ),
  ),
  PantheonCard(
    id: 'prachanda',
    name: 'Vajra Prachanda',
    subtitle: 'Legacy Opening Spear',
    era: PantheonEra.legacy,
    rarity: CardRarity.rare,
    modelFile: 'me1_nnue_prachanda_1024hm_v6.bin',
    openingStat: 90,
    tacticsStat: 85,
    promotionStat: 78,
    endgameStat: 76,
    labMetricBadge: 'Opening Donor · High Tempo',
    unlockXpCost: 0,
    personality: EnginePersonality(
      archetype: 'Opening Storm',
      signatureAbility: 'First-Strike Tempo',
      playstyleSummary: 'Plays fast, rejects quiet draws, and hunts king-side attacks early.',
      contemptCp: 35,
      aggression: 1.30,
      pawnPushBias: 1.05,
      defaultMoveTimeMs: 180,
      fallbackDepth: 2,
      onMatchStart: 'No quiet draws today.',
      onPlayerBlunder: 'Your pawn shelter just cracked.',
      onVajraStrike: 'Prachanda charges straight down the center.',
      onWin: 'Initiative beats hesitation.',
    ),
  ),
  PantheonCard(
    id: 'siddhi',
    name: 'Vajra Siddhi',
    subtitle: 'v35 SWA · Positional Grinder',
    era: PantheonEra.legacy,
    rarity: CardRarity.rare,
    modelFile: 'me1_nnue_v35_swa_1024hm_v6.bin',
    openingStat: 84,
    tacticsStat: 86,
    promotionStat: 94,
    endgameStat: 85,
    labMetricBadge: 'SF12 Promo MAE 254.7',
    unlockXpCost: 0,
    personality: EnginePersonality(
      archetype: 'Patient Builder',
      signatureAbility: 'Quiet Squeeze',
      playstyleSummary: 'Solid positional chess that converts small pawn edges cleanly.',
      contemptCp: 10,
      aggression: 0.95,
      pawnPushBias: 1.20,
      defaultMoveTimeMs: 200,
      fallbackDepth: 2,
      onMatchStart: 'Steady squares, clean structure.',
      onPlayerBlunder: 'One slip—and the passed pawn decides it.',
      onVajraStrike: 'Siddhi locks down the key square.',
      onWin: 'Small edges add up to mate.',
    ),
  ),
];
