import 'dart:async';
import 'dart:math';

import 'package:dartchess/dartchess.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../engine/vajra_native_engine.dart';
import '../models/pantheon_card.dart';
import '../state/app_state.dart';
import '../theme/vajra_theme.dart';
import '../widgets/pantheon_crest.dart';
import '../widgets/staunton_piece.dart';
import '../widgets/vajra_board.dart';

class PlayScreen extends ConsumerStatefulWidget {
  const PlayScreen({super.key});

  @override
  ConsumerState<PlayScreen> createState() => _PlayScreenState();
}

class _PlayScreenState extends ConsumerState<PlayScreen> {
  Position _position = Chess.initial;
  final List<Position> _history = [Chess.initial];
  final List<String> _sanMoves = [];
  final List<int> _playerMoveLossCp = [];
  NormalMove? _lastMove;
  NormalMove? _hintMove;
  Side _playerSide = Side.white;
  bool _passAndPlay = false;
  bool _engineThinking = false;
  int _evalCpWhite = 15;
  int _lastDepth = 0;
  String _commentary = '';
  bool _gameOverShown = false;
  bool _showStrike = false;
  String _strikeLabel = 'VAJRA STRIKE';
  int _gameGen = 0;

  int _whiteSeconds = 300;
  int _blackSeconds = 300;
  Timer? _clockTimer;
  Timer? _strikeTimer;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addPostFrameCallback((_) => _startNewGame());
  }

  @override
  void dispose() {
    _clockTimer?.cancel();
    _strikeTimer?.cancel();
    super.dispose();
  }

  void _triggerStrike(String label) {
    if (!ref.read(appStateProvider).strikesEnabled) return;
    _strikeTimer?.cancel();
    setState(() {
      _showStrike = true;
      _strikeLabel = label;
    });
    _strikeTimer = Timer(const Duration(milliseconds: 900), () {
      if (mounted) setState(() => _showStrike = false);
    });
  }

  void _startClock() {
    _clockTimer?.cancel();
    final tc = ref.read(appStateProvider).timeControl;
    if (tc == TimeControlPreset.unlimited) return;
    _clockTimer = Timer.periodic(const Duration(seconds: 1), (_) {
      if (!mounted || _position.isGameOver) return;
      setState(() {
        if (_position.turn == Side.white) {
          if (_whiteSeconds > 0) _whiteSeconds--;
        } else {
          if (_blackSeconds > 0) _blackSeconds--;
        }
      });
      if (_whiteSeconds == 0 || _blackSeconds == 0) {
        _clockTimer?.cancel();
        if (_passAndPlay) {
          _handleGameEnd('draw', _whiteSeconds == 0 ? 'Black wins on time' : 'White wins on time');
        } else {
          final playerLost = (_whiteSeconds == 0 && _playerSide == Side.white) ||
              (_blackSeconds == 0 && _playerSide == Side.black);
          _handleGameEnd(playerLost ? 'loss' : 'win', 'Time expired');
        }
      }
    });
  }

  void _startNewGame({Side? playerSide, bool? passAndPlay}) {
    final app = ref.read(appStateProvider);
    final opp = app.selectedOpponent;
    _clockTimer?.cancel();
    _gameGen++;
    setState(() {
      if (passAndPlay != null) _passAndPlay = passAndPlay;
      _playerSide = playerSide ?? _playerSide;
      _position = Chess.initial;
      _history
        ..clear()
        ..add(Chess.initial);
      _sanMoves.clear();
      _playerMoveLossCp.clear();
      _lastMove = null;
      _hintMove = null;
      _engineThinking = false;
      _evalCpWhite = 15;
      _lastDepth = 0;
      _gameOverShown = false;
      _showStrike = false;
      _commentary = _passAndPlay ? 'Local Friend Room · Pass & Play' : opp.personality.onMatchStart;
      _whiteSeconds = app.timeControl.initialSeconds;
      _blackSeconds = app.timeControl.initialSeconds;
    });
    _startClock();
    if (!_passAndPlay && _playerSide == Side.black) {
      _triggerEngineMove();
    }
  }

  Future<Role?> _pickPromotionRole(Side side) {
    const roles = [Role.queen, Role.rook, Role.bishop, Role.knight];
    return showDialog<Role>(
      context: context,
      builder: (ctx) => AlertDialog(
        backgroundColor: VajraColors.surface,
        title: const Text('Promote Pawn', style: TextStyle(fontWeight: FontWeight.w800)),
        content: Row(
          mainAxisAlignment: MainAxisAlignment.spaceEvenly,
          children: roles.map((r) {
            return InkWell(
              borderRadius: BorderRadius.circular(12),
              onTap: () => Navigator.of(ctx).pop(r),
              child: Container(
                padding: const EdgeInsets.all(8),
                decoration: BoxDecoration(
                  color: VajraColors.card,
                  borderRadius: BorderRadius.circular(12),
                  border: Border.all(color: VajraColors.brass.withValues(alpha: 0.45)),
                ),
                child: StauntonPiece(piece: Piece(color: side, role: r), size: 38),
              ),
            );
          }).toList(),
        ),
      ),
    );
  }

  Future<void> _onUserMove(NormalMove move) async {
    if (_engineThinking || _position.isGameOver) return;
    if (!_passAndPlay && _position.turn != _playerSide) return;

    NormalMove resolved = move;
    final piece = _position.board.pieceAt(move.from);
    final toRank = move.to.value >> 3;
    if (piece?.role == Role.pawn && (toRank == 7 || toRank == 0) && move.promotion == null) {
      final chosen = await _pickPromotionRole(_position.turn);
      if (chosen == null || !mounted) return;
      resolved = NormalMove(from: move.from, to: move.to, promotion: chosen);
    }

    if (!_position.isLegal(resolved)) return;

    final isCapture = _position.board.pieceAt(resolved.to) != null;
    final (nextPos, san) = _position.makeSan(resolved);
    final app = ref.read(appStateProvider);
    if (app.hapticsEnabled) HapticFeedback.lightImpact();

    setState(() {
      _position = nextPos;
      _history.add(nextPos);
      _sanMoves.add(san);
      _lastMove = resolved;
      _hintMove = null;
      if (app.timeControl.incrementSeconds > 0) {
        if (nextPos.turn == Side.black) {
          _whiteSeconds += app.timeControl.incrementSeconds;
        } else {
          _blackSeconds += app.timeControl.incrementSeconds;
        }
      }
    });

    if (isCapture && nextPos.isCheck) {
      _triggerStrike('VAJRA STRIKE');
    }

    if (_checkTerminal()) return;
    if (!_passAndPlay) {
      await _triggerEngineMove();
    }
  }

  Future<void> _triggerEngineMove() async {
    if (_position.isGameOver) return;
    final gen = _gameGen;
    final opp = ref.read(appStateProvider).selectedOpponent;
    final prevEval = _evalCpWhite;

    setState(() => _engineThinking = true);
    final out = await VajraEngineService.instance.search(
      fen: _position.fen,
      card: opp,
    );
    if (!mounted || gen != _gameGen) return;

    final parsed = Move.parse(out.uciMove);
    if (parsed is NormalMove && _position.isLegal(parsed)) {
      final (nextPos, san) = _position.makeSan(parsed);
      final app = ref.read(appStateProvider);
      if (app.hapticsEnabled) HapticFeedback.selectionClick();

      // Track player accuracy via centipawn loss
      final playerCpLoss = _playerSide == Side.white
          ? max(0, prevEval - out.evalCpWhite)
          : max(0, out.evalCpWhite - prevEval);
      _playerMoveLossCp.add(playerCpLoss);

      String nextLine = _commentary;
      if (playerCpLoss >= 180) {
        nextLine = opp.personality.onPlayerBlunder;
        _triggerStrike('${opp.name.replaceFirst('Vajra ', '').toUpperCase()} STRIKE');
      } else if (playerCpLoss >= 80) {
        nextLine = opp.personality.onVajraStrike;
      }

      setState(() {
        _position = nextPos;
        _history.add(nextPos);
        _sanMoves.add(san);
        _lastMove = parsed;
        _evalCpWhite = out.evalCpWhite;
        _lastDepth = out.depth;
        _commentary = nextLine;
        _engineThinking = false;
      });
      _checkTerminal();
    } else {
      setState(() => _engineThinking = false);
    }
  }

  Future<void> _allyAssist() async {
    if (_engineThinking || _position.isGameOver || _passAndPlay || _position.turn != _playerSide) {
      return;
    }
    final gen = _gameGen;
    final ally = ref.read(appStateProvider).activeAlly;
    setState(() {
      _engineThinking = true;
      _commentary = '${ally.name} scanning best tactic...';
    });
    final out = await VajraEngineService.instance.search(
      fen: _position.fen,
      card: ally,
      overrideMoveTimeMs: 240,
    );
    if (!mounted || gen != _gameGen) return;
    final parsed = Move.parse(out.uciMove);
    setState(() {
      _engineThinking = false;
      if (parsed is NormalMove) {
        _hintMove = parsed;
        _evalCpWhite = out.evalCpWhite;
        _commentary = '${ally.name}: "${ally.personality.signatureAbility} recommends ${parsed.uci}"';
      }
    });
  }

  void _undoMove() {
    final step = _passAndPlay ? 1 : 2;
    if (_history.length <= step) return;
    _gameGen++;
    setState(() {
      _engineThinking = false;
      for (int i = 0; i < step; i++) {
        _history.removeLast();
        if (_sanMoves.isNotEmpty) _sanMoves.removeLast();
      }
      if (!_passAndPlay && _playerMoveLossCp.isNotEmpty) _playerMoveLossCp.removeLast();
      _position = _history.last;
      _lastMove = null;
      _hintMove = null;
    });
  }

  int _computeAccuracyPct() {
    if (_playerMoveLossCp.isEmpty) return 100;
    final avgLoss = _playerMoveLossCp.reduce((a, b) => a + b) / _playerMoveLossCp.length;
    return (103.1668 * exp(-0.004354 * avgLoss) - 3.1669).round().clamp(15, 99);
  }

  bool _checkTerminal() {
    if (!_position.isGameOver || _gameOverShown) return false;
    _clockTimer?.cancel();
    if (_position.isCheckmate) {
      _triggerStrike('CHECKMATE');
      final winner = _position.turn.opposite;
      if (_passAndPlay) {
        _handleGameEnd('draw', winner == Side.white ? 'White wins by checkmate' : 'Black wins by checkmate');
      } else {
        _handleGameEnd(winner == _playerSide ? 'win' : 'loss', 'Checkmate');
      }
    } else {
      _handleGameEnd('draw', _position.isStalemate ? 'Stalemate' : 'Draw');
    }
    return true;
  }

  void _handleGameEnd(String outcome, String reason) {
    if (_gameOverShown) return;
    _gameOverShown = true;
    final opp = ref.read(appStateProvider).selectedOpponent;
    if (!_passAndPlay) {
      ref.read(appStateProvider.notifier).recordGameResult(outcome: outcome);
    }
    final acc = _computeAccuracyPct();
    final blunders = _playerMoveLossCp.where((c) => c >= 180).length;
    final xpGain = _passAndPlay ? 0 : (outcome == 'win' ? 40 : (outcome == 'draw' ? 20 : 10));

    showDialog<void>(
      context: context,
      builder: (ctx) => AlertDialog(
        backgroundColor: VajraColors.surface,
        shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(18)),
        title: Text(
          _passAndPlay
              ? reason
              : (outcome == 'win' ? 'Victory · $reason' : (outcome == 'draw' ? 'Draw · $reason' : 'Defeat · $reason')),
          style: TextStyle(
            color: outcome == 'win'
                ? VajraColors.sage
                : (outcome == 'draw' ? VajraColors.brassLight : VajraColors.crimson),
            fontWeight: FontWeight.w800,
          ),
        ),
        content: Column(
          mainAxisSize: MainAxisSize.min,
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            if (!_passAndPlay) ...[
              Text(
                outcome == 'loss' ? opp.personality.onWin : 'Strong game against ${opp.name}.',
                style: const TextStyle(color: VajraColors.ivory, fontSize: 13),
              ),
              const SizedBox(height: 12),
              Row(
                children: [
                  Expanded(
                    child: _ReviewMetric(label: 'ACCURACY', value: '$acc%', color: VajraColors.sage),
                  ),
                  const SizedBox(width: 8),
                  Expanded(
                    child: _ReviewMetric(label: 'BLUNDERS', value: '$blunders', color: VajraColors.crimson),
                  ),
                  const SizedBox(width: 8),
                  Expanded(
                    child: _ReviewMetric(label: 'XP', value: '+$xpGain', color: VajraColors.brassLight),
                  ),
                ],
              ),
            ],
          ],
        ),
        actions: [
          TextButton(
            onPressed: () {
              Clipboard.setData(ClipboardData(text: _buildPgn()));
              Navigator.of(ctx).pop();
              ScaffoldMessenger.of(context).showSnackBar(
                const SnackBar(content: Text('PGN copied to clipboard')),
              );
            },
            child: const Text('Copy PGN'),
          ),
          FilledButton(
            onPressed: () {
              Navigator.of(ctx).pop();
              _startNewGame();
            },
            child: const Text('Rematch'),
          ),
        ],
      ),
    );
  }

  void _openDailyPuzzle() {
    final solved = ref.read(appStateProvider).solvedPuzzles;
    final puzzle = dailyPuzzles.firstWhere(
      (p) => !solved.contains(p.id),
      orElse: () => dailyPuzzles.first,
    );
    showDialog<void>(
      context: context,
      builder: (ctx) => _DailyPuzzleDialog(
        puzzle: puzzle,
        theme: ref.read(appStateProvider).boardTheme,
        onSolved: () {
          ref.read(appStateProvider.notifier).markPuzzleSolved(puzzle.id);
          Navigator.of(ctx).pop();
          ScaffoldMessenger.of(context).showSnackBar(
            const SnackBar(content: Text('Puzzle solved! +35 XP earned.')),
          );
        },
      ),
    );
  }

  String _buildPgn() {
    final buf = StringBuffer();
    for (int i = 0; i < _sanMoves.length; i += 2) {
      buf.write('${(i ~/ 2) + 1}. ${_sanMoves[i]} ');
      if (i + 1 < _sanMoves.length) buf.write('${_sanMoves[i + 1]} ');
    }
    return buf.toString().trim();
  }

  String _fmtClock(int secs) =>
      '${(secs ~/ 60).toString().padLeft(2, '0')}:${(secs % 60).toString().padLeft(2, '0')}';

  @override
  Widget build(BuildContext context) {
    ref.listen<String>(
      appStateProvider.select((s) => s.selectedOpponentId),
      (prev, next) {
        if (prev != null && prev != next) _startNewGame(passAndPlay: false);
      },
    );

    final app = ref.watch(appStateProvider);
    final opp = app.selectedOpponent;
    final ally = app.activeAlly;

    final evalFraction = (1.0 / (1.0 + exp(-_evalCpWhite / 320.0))).clamp(0.04, 0.96);
    final evalText = _evalCpWhite.abs() > 15000
        ? 'M'
        : '${_evalCpWhite >= 0 ? '+' : ''}${(_evalCpWhite / 100.0).toStringAsFixed(1)}';

    final topClock = _playerSide == Side.white ? _blackSeconds : _whiteSeconds;
    final bottomClock = _playerSide == Side.white ? _whiteSeconds : _blackSeconds;
    final showClocks = app.timeControl != TimeControlPreset.unlimited;

    return SafeArea(
      child: LayoutBuilder(
        builder: (context, constraints) {
          final boardSize = min(constraints.maxWidth - 44, constraints.maxHeight * 0.52).clamp(240.0, 460.0);
          return SingleChildScrollView(
            padding: const EdgeInsets.fromLTRB(12, 6, 12, 16),
            child: Column(
              children: [
                // Mode Toggle + Daily Puzzle Pill
                Row(
                  children: [
                    Expanded(
                      child: SegmentedButton<bool>(
                        segments: const [
                          ButtonSegment(value: false, label: Text('Pantheon', style: TextStyle(fontSize: 12))),
                          ButtonSegment(value: true, label: Text('Friend Room', style: TextStyle(fontSize: 12))),
                        ],
                        selected: {_passAndPlay},
                        onSelectionChanged: (s) => _startNewGame(passAndPlay: s.first),
                      ),
                    ),
                    const SizedBox(width: 8),
                    OutlinedButton.icon(
                      onPressed: _openDailyPuzzle,
                      icon: const Icon(Icons.extension_outlined, size: 16, color: VajraColors.brassLight),
                      label: const Text('Puzzle', style: TextStyle(fontSize: 12, color: VajraColors.ivory)),
                      style: OutlinedButton.styleFrom(
                        side: const BorderSide(color: VajraColors.border),
                        padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 10),
                      ),
                    ),
                  ],
                ),
                const SizedBox(height: 8),

                // Top Opponent Bar
                Container(
                  padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 8),
                  decoration: BoxDecoration(
                    color: VajraColors.surface,
                    borderRadius: BorderRadius.circular(14),
                    border: Border.all(color: VajraColors.border),
                  ),
                  child: Row(
                    children: [
                      if (!_passAndPlay)
                        PantheonCrest(cardId: opp.id, color: opp.accentColor, size: 36)
                      else
                        const Icon(Icons.person_outline, color: VajraColors.muted, size: 28),
                      const SizedBox(width: 10),
                      Expanded(
                        child: Column(
                          crossAxisAlignment: CrossAxisAlignment.start,
                          children: [
                            Text(
                              _passAndPlay ? 'Player 2 (Black)' : opp.name,
                              maxLines: 1,
                              overflow: TextOverflow.ellipsis,
                              style: const TextStyle(fontWeight: FontWeight.w800, fontSize: 14),
                            ),
                            Text(
                              _engineThinking ? 'Thinking (d$_lastDepth)...' : _commentary,
                              maxLines: 1,
                              overflow: TextOverflow.ellipsis,
                              style: const TextStyle(color: VajraColors.muted, fontSize: 11),
                            ),
                          ],
                        ),
                      ),
                      if (showClocks)
                        Container(
                          padding: const EdgeInsets.symmetric(horizontal: 9, vertical: 5),
                          decoration: BoxDecoration(
                            color: VajraColors.bg,
                            borderRadius: BorderRadius.circular(8),
                            border: Border.all(color: VajraColors.border),
                          ),
                          child: Text(
                            _fmtClock(topClock),
                            style: const TextStyle(fontFamily: 'monospace', fontWeight: FontWeight.w800, fontSize: 13),
                          ),
                        ),
                    ],
                  ),
                ),
                const SizedBox(height: 8),

                // Eval Bar + Vector Staunton Board
                Row(
                  mainAxisAlignment: MainAxisAlignment.center,
                  children: [
                    Container(
                      width: 20,
                      height: boardSize,
                      decoration: BoxDecoration(
                        color: const Color(0xFF202531),
                        borderRadius: BorderRadius.circular(6),
                        border: Border.all(color: VajraColors.border),
                      ),
                      clipBehavior: Clip.antiAlias,
                      child: Stack(
                        alignment: Alignment.bottomCenter,
                        children: [
                          AnimatedContainer(
                            duration: const Duration(milliseconds: 280),
                            width: 20,
                            height: boardSize * evalFraction,
                            color: VajraColors.ivory,
                          ),
                          Positioned(
                            top: 4,
                            child: Text(
                              evalText,
                              style: TextStyle(
                                fontSize: 7.5,
                                fontWeight: FontWeight.w900,
                                color: evalFraction > 0.85 ? VajraColors.bg : VajraColors.ivory,
                              ),
                            ),
                          ),
                        ],
                      ),
                    ),
                    const SizedBox(width: 8),
                    VajraChessboard(
                      size: boardSize,
                      position: _position,
                      orientation: _passAndPlay ? _position.turn : _playerSide,
                      playerSide: _passAndPlay ? null : _playerSide,
                      lastMove: _lastMove,
                      hintMove: _hintMove,
                      theme: app.boardTheme,
                      showStrike: _showStrike,
                      strikeLabel: _strikeLabel,
                      onMove: _onUserMove,
                    ),
                  ],
                ),
                const SizedBox(height: 8),

                // Bottom Player + Active Ally Companion Bar
                Container(
                  padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 8),
                  decoration: BoxDecoration(
                    color: VajraColors.surface,
                    borderRadius: BorderRadius.circular(14),
                    border: Border.all(color: VajraColors.border),
                  ),
                  child: Row(
                    children: [
                      if (!_passAndPlay)
                        PantheonCrest(cardId: ally.id, color: ally.accentColor, size: 32)
                      else
                        const Icon(Icons.person, color: VajraColors.brassLight, size: 26),
                      const SizedBox(width: 8),
                      Expanded(
                        child: Column(
                          crossAxisAlignment: CrossAxisAlignment.start,
                          children: [
                            Text(
                              _passAndPlay ? 'Player 1 (White)' : 'You · Ally: ${ally.name.replaceFirst('Vajra ', '')}',
                              maxLines: 1,
                              overflow: TextOverflow.ellipsis,
                              style: const TextStyle(fontWeight: FontWeight.w700, fontSize: 13),
                            ),
                            if (!_passAndPlay)
                              Text(
                                'Ability: ${ally.personality.signatureAbility}',
                                style: const TextStyle(fontSize: 10, color: VajraColors.muted),
                              ),
                          ],
                        ),
                      ),
                      if (!_passAndPlay)
                        TextButton.icon(
                          onPressed: _allyAssist,
                          icon: const Icon(Icons.auto_fix_high, size: 15, color: VajraColors.brassLight),
                          label: const Text('Assist', style: TextStyle(fontSize: 11, color: VajraColors.brassLight)),
                        ),
                      if (showClocks)
                        Container(
                          padding: const EdgeInsets.symmetric(horizontal: 9, vertical: 5),
                          decoration: BoxDecoration(
                            color: VajraColors.bg,
                            borderRadius: BorderRadius.circular(8),
                            border: Border.all(color: VajraColors.brass.withValues(alpha: 0.45)),
                          ),
                          child: Text(
                            _fmtClock(bottomClock),
                            style: const TextStyle(
                              fontFamily: 'monospace',
                              fontWeight: FontWeight.w800,
                              color: VajraColors.brassLight,
                              fontSize: 13,
                            ),
                          ),
                        ),
                    ],
                  ),
                ),
                const SizedBox(height: 8),

                // Compact Action Bar
                Row(
                  mainAxisAlignment: MainAxisAlignment.spaceEvenly,
                  children: [
                    _BarBtn(icon: Icons.undo, label: 'Undo', onTap: _undoMove),
                    _BarBtn(
                      icon: Icons.swap_vert,
                      label: 'Flip',
                      onTap: () => _startNewGame(
                        playerSide: _playerSide == Side.white ? Side.black : Side.white,
                      ),
                    ),
                    _BarBtn(icon: Icons.refresh, label: 'New', onTap: () => _startNewGame()),
                    _BarBtn(
                      icon: Icons.flag_outlined,
                      label: 'Resign',
                      onTap: () {
                        if (!_position.isGameOver) _handleGameEnd('loss', 'Resignation');
                      },
                    ),
                  ],
                ),

                if (_sanMoves.isNotEmpty) ...[
                  const SizedBox(height: 8),
                  Container(
                    width: double.infinity,
                    padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 7),
                    decoration: BoxDecoration(
                      color: VajraColors.surface,
                      borderRadius: BorderRadius.circular(10),
                      border: Border.all(color: VajraColors.border),
                    ),
                    child: Text(
                      _buildPgn(),
                      maxLines: 2,
                      overflow: TextOverflow.ellipsis,
                      style: const TextStyle(fontFamily: 'monospace', fontSize: 11, color: VajraColors.muted),
                    ),
                  ),
                ],
              ],
            ),
          );
        },
      ),
    );
  }
}

class _DailyPuzzleDialog extends StatefulWidget {
  final TacticalPuzzle puzzle;
  final VajraBoardTheme theme;
  final VoidCallback onSolved;

  const _DailyPuzzleDialog({
    required this.puzzle,
    required this.theme,
    required this.onSolved,
  });

  @override
  State<_DailyPuzzleDialog> createState() => _DailyPuzzleDialogState();
}

class _DailyPuzzleDialogState extends State<_DailyPuzzleDialog> {
  late Position _pos;
  String _feedback = 'Find the winning move for White';
  bool _showHint = false;

  @override
  void initState() {
    super.initState();
    _pos = Chess.fromSetup(Setup.parseFen(widget.puzzle.fen));
  }

  Future<void> _onMove(NormalMove m) async {
    if (m.uci == widget.puzzle.solutionUci || '${m.uci}q' == widget.puzzle.solutionUci) {
      widget.onSolved();
    } else {
      setState(() => _feedback = 'Not quite—try another tactical strike.');
    }
  }

  @override
  Widget build(BuildContext context) {
    return AlertDialog(
      backgroundColor: VajraColors.surface,
      shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(18)),
      title: Text(widget.puzzle.title, style: const TextStyle(fontWeight: FontWeight.w800, fontSize: 16)),
      content: Column(
        mainAxisSize: MainAxisSize.min,
        children: [
          VajraChessboard(
            size: 248,
            position: _pos,
            orientation: _pos.turn,
            playerSide: _pos.turn,
            theme: widget.theme,
            onMove: _onMove,
          ),
          const SizedBox(height: 10),
          Text(_feedback, style: const TextStyle(fontSize: 12, color: VajraColors.ivory)),
          if (_showHint) ...[
            const SizedBox(height: 6),
            Text(widget.puzzle.hint, style: const TextStyle(fontSize: 11, color: VajraColors.brassLight)),
          ],
        ],
      ),
      actions: [
        TextButton(
          onPressed: () => setState(() => _showHint = true),
          child: const Text('Hint'),
        ),
        TextButton(
          onPressed: () => Navigator.of(context).pop(),
          child: const Text('Close'),
        ),
      ],
    );
  }
}

class _ReviewMetric extends StatelessWidget {
  final String label;
  final String value;
  final Color color;
  const _ReviewMetric({required this.label, required this.value, required this.color});

  @override
  Widget build(BuildContext context) {
    return Container(
      padding: const EdgeInsets.symmetric(vertical: 8),
      decoration: BoxDecoration(
        color: VajraColors.card,
        borderRadius: BorderRadius.circular(10),
        border: Border.all(color: VajraColors.border),
      ),
      child: Column(
        children: [
          Text(value, style: TextStyle(fontSize: 15, fontWeight: FontWeight.w900, color: color)),
          Text(label, style: const TextStyle(fontSize: 9, color: VajraColors.muted, fontWeight: FontWeight.w700)),
        ],
      ),
    );
  }
}

class _BarBtn extends StatelessWidget {
  final IconData icon;
  final String label;
  final VoidCallback onTap;
  const _BarBtn({required this.icon, required this.label, required this.onTap});

  @override
  Widget build(BuildContext context) {
    return InkWell(
      onTap: onTap,
      borderRadius: BorderRadius.circular(10),
      child: Padding(
        padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 6),
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            Icon(icon, size: 19, color: VajraColors.ivory),
            const SizedBox(height: 2),
            Text(label, style: const TextStyle(fontSize: 10, color: VajraColors.muted, fontWeight: FontWeight.w600)),
          ],
        ),
      ),
    );
  }
}
