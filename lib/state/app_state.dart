import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:shared_preferences/shared_preferences.dart';

import '../models/pantheon_card.dart';
import '../theme/vajra_theme.dart';

enum TimeControlPreset { blitz3_2, blitz5_0, rapid10_0, unlimited }

extension TimeControlPresetX on TimeControlPreset {
  String get label {
    switch (this) {
      case TimeControlPreset.blitz3_2:
        return '3+2 Blitz';
      case TimeControlPreset.blitz5_0:
        return '5+0 Blitz';
      case TimeControlPreset.rapid10_0:
        return '10+0 Rapid';
      case TimeControlPreset.unlimited:
        return 'Unlimited';
    }
  }

  int get initialSeconds {
    switch (this) {
      case TimeControlPreset.blitz3_2:
        return 180;
      case TimeControlPreset.blitz5_0:
        return 300;
      case TimeControlPreset.rapid10_0:
        return 600;
      case TimeControlPreset.unlimited:
        return 0;
    }
  }

  int get incrementSeconds => this == TimeControlPreset.blitz3_2 ? 2 : 0;
}

class VajraAppState {
  final int xp;
  final Set<String> unlockedIds;
  final Set<String> solvedPuzzles;
  final String selectedOpponentId;
  final String activeAllyId;
  final int wins;
  final int draws;
  final int losses;
  final VajraBoardTheme boardTheme;
  final TimeControlPreset timeControl;
  final bool hapticsEnabled;
  final bool strikesEnabled;
  final int activeTabIndex;

  const VajraAppState({
    required this.xp,
    required this.unlockedIds,
    required this.solvedPuzzles,
    required this.selectedOpponentId,
    required this.activeAllyId,
    required this.wins,
    required this.draws,
    required this.losses,
    required this.boardTheme,
    required this.timeControl,
    required this.hapticsEnabled,
    required this.strikesEnabled,
    required this.activeTabIndex,
  });

  factory VajraAppState.initial() => const VajraAppState(
        xp: 120,
        unlockedIds: {'kodaanda_maha', 'dhanusha', 'skanda', 'prachanda', 'siddhi'},
        solvedPuzzles: {},
        selectedOpponentId: 'kodaanda_maha',
        activeAllyId: 'skanda',
        wins: 0,
        draws: 0,
        losses: 0,
        boardTheme: VajraBoardTheme.walnutCream,
        timeControl: TimeControlPreset.blitz5_0,
        hapticsEnabled: true,
        strikesEnabled: true,
        activeTabIndex: 0,
      );

  PantheonCard get selectedOpponent => curatedPantheonRoster.firstWhere(
        (c) => c.id == selectedOpponentId,
        orElse: () => curatedPantheonRoster.first,
      );

  PantheonCard get activeAlly => curatedPantheonRoster.firstWhere(
        (c) => c.id == activeAllyId,
        orElse: () => curatedPantheonRoster[3],
      );

  VajraAppState copyWith({
    int? xp,
    Set<String>? unlockedIds,
    Set<String>? solvedPuzzles,
    String? selectedOpponentId,
    String? activeAllyId,
    int? wins,
    int? draws,
    int? losses,
    VajraBoardTheme? boardTheme,
    TimeControlPreset? timeControl,
    bool? hapticsEnabled,
    bool? strikesEnabled,
    int? activeTabIndex,
  }) {
    return VajraAppState(
      xp: xp ?? this.xp,
      unlockedIds: unlockedIds ?? this.unlockedIds,
      solvedPuzzles: solvedPuzzles ?? this.solvedPuzzles,
      selectedOpponentId: selectedOpponentId ?? this.selectedOpponentId,
      activeAllyId: activeAllyId ?? this.activeAllyId,
      wins: wins ?? this.wins,
      draws: draws ?? this.draws,
      losses: losses ?? this.losses,
      boardTheme: boardTheme ?? this.boardTheme,
      timeControl: timeControl ?? this.timeControl,
      hapticsEnabled: hapticsEnabled ?? this.hapticsEnabled,
      strikesEnabled: strikesEnabled ?? this.strikesEnabled,
      activeTabIndex: activeTabIndex ?? this.activeTabIndex,
    );
  }
}

class VajraAppNotifier extends StateNotifier<VajraAppState> {
  VajraAppNotifier() : super(VajraAppState.initial()) {
    _load();
  }

  Future<void> _load() async {
    final prefs = await SharedPreferences.getInstance();
    final savedUnlocked = prefs.getStringList('unlocked_cards');
    final savedPuzzles = prefs.getStringList('solved_puzzles');
    state = state.copyWith(
      xp: prefs.getInt('xp') ?? state.xp,
      unlockedIds: savedUnlocked != null ? savedUnlocked.toSet() : state.unlockedIds,
      solvedPuzzles: savedPuzzles != null ? savedPuzzles.toSet() : state.solvedPuzzles,
      selectedOpponentId: prefs.getString('selected_opponent') ?? state.selectedOpponentId,
      activeAllyId: prefs.getString('active_ally') ?? state.activeAllyId,
      wins: prefs.getInt('wins') ?? 0,
      draws: prefs.getInt('draws') ?? 0,
      losses: prefs.getInt('losses') ?? 0,
      boardTheme: VajraBoardTheme.values[
          (prefs.getInt('board_theme') ?? 0).clamp(0, VajraBoardTheme.values.length - 1)],
      timeControl: TimeControlPreset.values[
          (prefs.getInt('time_control') ?? 1).clamp(0, TimeControlPreset.values.length - 1)],
      hapticsEnabled: prefs.getBool('haptics') ?? true,
      strikesEnabled: prefs.getBool('strikes') ?? true,
    );
  }

  Future<void> _persist() async {
    final prefs = await SharedPreferences.getInstance();
    await prefs.setInt('xp', state.xp);
    await prefs.setStringList('unlocked_cards', state.unlockedIds.toList());
    await prefs.setStringList('solved_puzzles', state.solvedPuzzles.toList());
    await prefs.setString('selected_opponent', state.selectedOpponentId);
    await prefs.setString('active_ally', state.activeAllyId);
    await prefs.setInt('wins', state.wins);
    await prefs.setInt('draws', state.draws);
    await prefs.setInt('losses', state.losses);
    await prefs.setInt('board_theme', state.boardTheme.index);
    await prefs.setInt('time_control', state.timeControl.index);
    await prefs.setBool('haptics', state.hapticsEnabled);
    await prefs.setBool('strikes', state.strikesEnabled);
  }

  void setTab(int idx) => state = state.copyWith(activeTabIndex: idx);

  void battleCard(String cardId) {
    if (!state.unlockedIds.contains(cardId)) return;
    state = state.copyWith(selectedOpponentId: cardId, activeTabIndex: 0);
    _persist();
  }

  void equipAlly(String cardId) {
    if (!state.unlockedIds.contains(cardId)) return;
    state = state.copyWith(activeAllyId: cardId);
    _persist();
  }

  bool unlockCard(PantheonCard card) {
    if (state.unlockedIds.contains(card.id)) return true;
    if (state.xp < card.unlockXpCost) return false;
    state = state.copyWith(
      xp: state.xp - card.unlockXpCost,
      unlockedIds: {...state.unlockedIds, card.id},
    );
    _persist();
    return true;
  }

  void markPuzzleSolved(String puzzleId) {
    if (state.solvedPuzzles.contains(puzzleId)) return;
    state = state.copyWith(
      xp: state.xp + 35,
      solvedPuzzles: {...state.solvedPuzzles, puzzleId},
    );
    _persist();
  }

  void recordGameResult({required String outcome}) {
    final xpGain = outcome == 'win' ? 40 : (outcome == 'draw' ? 20 : 10);
    state = state.copyWith(
      xp: state.xp + xpGain,
      wins: state.wins + (outcome == 'win' ? 1 : 0),
      draws: state.draws + (outcome == 'draw' ? 1 : 0),
      losses: state.losses + (outcome == 'loss' ? 1 : 0),
    );
    _persist();
  }

  void setBoardTheme(VajraBoardTheme theme) {
    state = state.copyWith(boardTheme: theme);
    _persist();
  }

  void setTimeControl(TimeControlPreset preset) {
    state = state.copyWith(timeControl: preset);
    _persist();
  }

  void setHaptics(bool enabled) {
    state = state.copyWith(hapticsEnabled: enabled);
    _persist();
  }

  void setStrikes(bool enabled) {
    state = state.copyWith(strikesEnabled: enabled);
    _persist();
  }
}

final appStateProvider = StateNotifierProvider<VajraAppNotifier, VajraAppState>(
  (ref) => VajraAppNotifier(),
);
