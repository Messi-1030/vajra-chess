import 'dart:async';
import 'dart:math';

import 'package:dartchess/dartchess.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../engine/vajra_native_engine.dart';
import '../models/pantheon_card.dart';
import '../state/app_state.dart';
import '../theme/vajra_theme.dart';
import '../widgets/vajra_board.dart';

class ClashScreen extends ConsumerStatefulWidget {
  const ClashScreen({super.key});

  @override
  ConsumerState<ClashScreen> createState() => _ClashScreenState();
}

class _ClashScreenState extends ConsumerState<ClashScreen> {
  PantheonCard _whiteCard = curatedPantheonRoster[0];
  PantheonCard _blackCard = curatedPantheonRoster[1];
  Position _pos = Chess.initial;
  NormalMove? _lastMove;
  bool _running = false;
  bool _overrideActive = false;
  int _overridesLeft = 2;
  int _boostsLeft = 1;
  bool _boostNextMove = false;
  bool _showStrike = false;
  int _clashGen = 0;
  int _evalCp = 0;
  int _moveDelayMs = 340;
  String _statusText = 'Pick two Pantheon champions and start the clash';
  final List<String> _moves = [];

  @override
  void dispose() {
    _clashGen++;
    _running = false;
    super.dispose();
  }

  void _flashStrike() {
    setState(() => _showStrike = true);
    Future<void>.delayed(const Duration(milliseconds: 800), () {
      if (mounted) setState(() => _showStrike = false);
    });
  }

  Future<void> _toggleRun() async {
    if (_running) {
      _clashGen++;
      setState(() {
        _running = false;
        _statusText = 'Paused at ply ${_moves.length}';
      });
      return;
    }
    if (_pos.isGameOver) _reset();
    _clashGen++;
    final myGen = _clashGen;
    setState(() {
      _running = true;
      _overrideActive = false;
      _statusText = '${_whiteCard.name.replaceFirst('Vajra ', '')} vs ${_blackCard.name.replaceFirst('Vajra ', '')}';
    });
    _loop(myGen);
  }

  void _activateOverride() {
    if (_overridesLeft <= 0 || _pos.isGameOver) return;
    _clashGen++;
    setState(() {
      _running = false;
      _overrideActive = true;
      _statusText = 'TRAINER OVERRIDE: Play the next move for ${_pos.turn == Side.white ? 'White' : 'Black'}!';
    });
  }

  void _activateBoost() {
    if (_boostsLeft <= 0 || _pos.isGameOver) return;
    setState(() {
      _boostsLeft--;
      _boostNextMove = true;
      _statusText = 'POWER BOOST ARMED (3x Search Depth)!';
    });
    _flashStrike();
  }

  Future<void> _onTrainerOverrideMove(NormalMove m) async {
    if (!_overrideActive || _pos.isGameOver) return;
    NormalMove resolved = m;
    final p = _pos.board.pieceAt(m.from);
    final toRank = m.to.value >> 3;
    if (p?.role == Role.pawn && (toRank == 7 || toRank == 0) && m.promotion == null) {
      resolved = NormalMove(from: m.from, to: m.to, promotion: Role.queen);
    }
    if (!_pos.isLegal(resolved)) return;
    final (next, san) = _pos.makeSan(resolved);
    setState(() {
      _pos = next;
      _lastMove = resolved;
      _moves.add(san);
      _overridesLeft--;
      _overrideActive = false;
      _statusText = 'Trainer played $san — resuming Clash!';
    });
    if (!_pos.isGameOver) _toggleRun();
  }

  Future<void> _loop(int myGen) async {
    while (_running && myGen == _clashGen && mounted && !_pos.isGameOver && _moves.length < 220) {
      final mover = _pos.turn == Side.white ? _whiteCard : _blackCard;
      final boosted = _boostNextMove;
      if (boosted) _boostNextMove = false;

      final out = await VajraEngineService.instance.search(
        fen: _pos.fen,
        card: mover,
        overrideMoveTimeMs: boosted ? 650 : 180,
        overrideFallbackDepth: boosted ? 4 : mover.personality.fallbackDepth,
      );
      if (!_running || myGen != _clashGen || !mounted) break;
      final m = Move.parse(out.uciMove);
      if (m is NormalMove && _pos.isLegal(m)) {
        final (next, san) = _pos.makeSan(m);
        setState(() {
          _pos = next;
          _lastMove = m;
          _evalCp = out.evalCpWhite;
          _moves.add(san);
        });
      } else {
        break;
      }
      await Future<void>.delayed(Duration(milliseconds: _moveDelayMs));
    }

    if (mounted && myGen == _clashGen) {
      setState(() {
        _running = false;
        if (_pos.isCheckmate) {
          final winner = _pos.turn == Side.white ? _blackCard.name : _whiteCard.name;
          _statusText = 'Checkmate · $winner wins';
        } else if (_pos.isGameOver) {
          _statusText = 'Draw after ${_moves.length} plies';
        }
      });
    }
  }

  void _reset() {
    _clashGen++;
    setState(() {
      _running = false;
      _overrideActive = false;
      _overridesLeft = 2;
      _boostsLeft = 1;
      _boostNextMove = false;
      _pos = Chess.initial;
      _lastMove = null;
      _evalCp = 0;
      _moves.clear();
      _statusText = 'Ready for Clash';
    });
  }

  @override
  Widget build(BuildContext context) {
    final app = ref.watch(appStateProvider);
    final evalFrac = (1.0 / (1.0 + exp(-_evalCp / 320.0))).clamp(0.05, 0.95);

    return LayoutBuilder(
      builder: (context, constraints) {
        final boardSize = min(constraints.maxWidth - 28, 400.0).clamp(240.0, 400.0);
        return SingleChildScrollView(
          padding: const EdgeInsets.fromLTRB(14, 10, 14, 24),
          child: Column(
            children: [
              Row(
                children: [
                  Expanded(
                    child: _CardPicker(
                      label: 'YOUR CHAMPION (WHITE)',
                      selected: _whiteCard,
                      onChanged: (c) => setState(() => _whiteCard = c),
                    ),
                  ),
                  const Padding(
                    padding: EdgeInsets.symmetric(horizontal: 8),
                    child: Text('VS', style: TextStyle(color: VajraColors.brassLight, fontWeight: FontWeight.w900)),
                  ),
                  Expanded(
                    child: _CardPicker(
                      label: 'RIVAL (BLACK)',
                      selected: _blackCard,
                      onChanged: (c) => setState(() => _blackCard = c),
                    ),
                  ),
                ],
              ),
              const SizedBox(height: 10),
              ClipRRect(
                borderRadius: BorderRadius.circular(6),
                child: SizedBox(
                  height: 8,
                  child: Row(
                    children: [
                      Flexible(flex: (evalFrac * 100).round(), child: Container(color: VajraColors.ivory)),
                      Flexible(flex: ((1.0 - evalFrac) * 100).round(), child: Container(color: const Color(0xFF202531))),
                    ],
                  ),
                ),
              ),
              const SizedBox(height: 10),
              VajraChessboard(
                size: boardSize,
                position: _pos,
                orientation: Side.white,
                interactive: _overrideActive,
                lastMove: _lastMove,
                theme: app.boardTheme,
                showStrike: _showStrike,
                strikeLabel: 'POWER BOOST',
                onMove: _onTrainerOverrideMove,
              ),
              const SizedBox(height: 10),
              Text(
                _statusText,
                textAlign: TextAlign.center,
                style: TextStyle(
                  fontWeight: FontWeight.w700,
                  fontSize: 12.5,
                  color: _overrideActive ? VajraColors.brassLight : VajraColors.ivory,
                ),
              ),
              const SizedBox(height: 10),

              // Trainer Powers Row (2 Overrides + 1 Power Boost)
              Row(
                children: [
                  Expanded(
                    child: OutlinedButton.icon(
                      onPressed: _overridesLeft > 0 ? _activateOverride : null,
                      icon: const Icon(Icons.pan_tool_alt_outlined, size: 16),
                      label: Text('Override ($_overridesLeft)'),
                      style: OutlinedButton.styleFrom(
                        foregroundColor: VajraColors.brassLight,
                        side: BorderSide(color: _overrideActive ? VajraColors.brassLight : VajraColors.border),
                      ),
                    ),
                  ),
                  const SizedBox(width: 8),
                  Expanded(
                    child: OutlinedButton.icon(
                      onPressed: _boostsLeft > 0 ? _activateBoost : null,
                      icon: const Icon(Icons.bolt, size: 16),
                      label: Text('Boost ($_boostsLeft)'),
                      style: OutlinedButton.styleFrom(
                        foregroundColor: VajraColors.amethyst,
                        side: const BorderSide(color: VajraColors.border),
                      ),
                    ),
                  ),
                ],
              ),
              const SizedBox(height: 8),

              Row(
                mainAxisAlignment: MainAxisAlignment.center,
                children: [
                  FilledButton.icon(
                    onPressed: _toggleRun,
                    icon: Icon(_running ? Icons.pause : Icons.play_arrow),
                    label: Text(_running ? 'Pause' : 'Start Clash'),
                    style: FilledButton.styleFrom(
                      backgroundColor: VajraColors.brass,
                      foregroundColor: VajraColors.bg,
                    ),
                  ),
                  const SizedBox(width: 8),
                  OutlinedButton.icon(
                    onPressed: _reset,
                    icon: const Icon(Icons.refresh, size: 18),
                    label: const Text('Reset'),
                  ),
                  const SizedBox(width: 8),
                  ChoiceChip(
                    label: Text(_moveDelayMs <= 120 ? 'Turbo' : 'Normal'),
                    selected: _moveDelayMs <= 120,
                    onSelected: (t) => setState(() => _moveDelayMs = t ? 80 : 340),
                  ),
                ],
              ),
            ],
          ),
        );
      },
    );
  }
}

class _CardPicker extends StatelessWidget {
  final String label;
  final PantheonCard selected;
  final ValueChanged<PantheonCard> onChanged;
  const _CardPicker({required this.label, required this.selected, required this.onChanged});

  @override
  Widget build(BuildContext context) {
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 6),
      decoration: BoxDecoration(
        color: VajraColors.surface,
        borderRadius: BorderRadius.circular(12),
        border: Border.all(color: VajraColors.border),
      ),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Text(label, style: const TextStyle(fontSize: 8.5, color: VajraColors.muted, fontWeight: FontWeight.w800)),
          DropdownButtonHideUnderline(
            child: DropdownButton<PantheonCard>(
              value: selected,
              isExpanded: true,
              dropdownColor: VajraColors.card,
              items: curatedPantheonRoster
                  .map((c) => DropdownMenuItem(
                        value: c,
                        child: Text(
                          c.name.replaceFirst('Vajra ', ''),
                          overflow: TextOverflow.ellipsis,
                          style: const TextStyle(fontSize: 12, fontWeight: FontWeight.w700),
                        ),
                      ))
                  .toList(),
              onChanged: (v) {
                if (v != null) onChanged(v);
              },
            ),
          ),
        ],
      ),
    );
  }
}
