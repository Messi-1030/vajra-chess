import 'dart:math';

import 'package:dartchess/dartchess.dart';
import 'package:flutter/material.dart';

import '../theme/vajra_theme.dart';
import 'staunton_piece.dart';
import 'vajra_strike_overlay.dart';

class VajraChessboard extends StatefulWidget {
  final double size;
  final Position position;
  final Side orientation;
  final bool interactive;
  final Side? playerSide;
  final NormalMove? lastMove;
  final NormalMove? hintMove;
  final VajraBoardTheme theme;
  final bool showStrike;
  final String strikeLabel;
  final Future<void> Function(NormalMove move)? onMove;

  const VajraChessboard({
    super.key,
    required this.size,
    required this.position,
    required this.orientation,
    required this.theme,
    this.interactive = true,
    this.playerSide,
    this.lastMove,
    this.hintMove,
    this.showStrike = false,
    this.strikeLabel = 'VAJRA STRIKE',
    this.onMove,
  });

  @override
  State<VajraChessboard> createState() => _VajraChessboardState();
}

class _VajraChessboardState extends State<VajraChessboard> {
  Square? _selected;

  @override
  void didUpdateWidget(covariant VajraChessboard oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.position.fen != widget.position.fen) {
      _selected = null;
    }
  }

  Square _squareAtGrid(int row, int col) {
    final rank = widget.orientation == Side.white ? (7 - row) : row;
    final file = widget.orientation == Side.white ? col : (7 - col);
    return Square(rank * 8 + file);
  }

  Offset _squareCenter(Square sq, double sqSize) {
    final file = sq.value & 7;
    final rank = sq.value >> 3;
    final col = widget.orientation == Side.white ? file : (7 - file);
    final row = widget.orientation == Side.white ? (7 - rank) : rank;
    return Offset((col + 0.5) * sqSize, (row + 0.5) * sqSize);
  }

  Set<Square> _legalTargetsFrom(Square from) {
    final targets = widget.position.legalMoves[from];
    if (targets == null) return const {};
    return targets.squares.toSet();
  }

  void _handleSquareTap(Square sq) {
    if (!widget.interactive || widget.onMove == null) return;
    if (widget.playerSide != null && widget.position.turn != widget.playerSide) {
      return;
    }

    if (_selected != null && _legalTargetsFrom(_selected!).contains(sq)) {
      final move = NormalMove(from: _selected!, to: sq);
      setState(() => _selected = null);
      widget.onMove!(move);
      return;
    }

    final piece = widget.position.board.pieceAt(sq);
    if (piece != null && piece.color == widget.position.turn) {
      setState(() => _selected = (_selected == sq) ? null : sq);
    } else {
      setState(() => _selected = null);
    }
  }

  @override
  Widget build(BuildContext context) {
    final pal = widget.theme.palette;
    final sqSize = widget.size / 8.0;
    final legalTargets = _selected != null ? _legalTargetsFrom(_selected!) : const <Square>{};
    final inCheckKing = widget.position.isCheck
        ? widget.position.board.kingOf(widget.position.turn)
        : null;

    return Container(
      width: widget.size,
      height: widget.size,
      decoration: BoxDecoration(
        borderRadius: BorderRadius.circular(10),
        border: Border.all(color: VajraColors.border, width: 1.5),
      ),
      clipBehavior: Clip.antiAlias,
      child: Stack(
        children: [
          Column(
            children: List.generate(8, (row) {
              return Row(
                children: List.generate(8, (col) {
                  final sq = _squareAtGrid(row, col);
                  final isLight = ((sq.value >> 3) + (sq.value & 7)) % 2 == 1;
                  final piece = widget.position.board.pieceAt(sq);
                  final isSelected = _selected == sq;
                  final isLast = widget.lastMove != null &&
                      (widget.lastMove!.from == sq || widget.lastMove!.to == sq);
                  final isLegal = legalTargets.contains(sq);
                  final isCheckSq = inCheckKing == sq;

                  Color bg = isLight ? pal.light : pal.dark;
                  if (isLast) bg = Color.alphaBlend(pal.lastMove, bg);
                  if (isSelected) bg = Color.alphaBlend(pal.selected, bg);
                  if (isCheckSq) bg = Color.alphaBlend(const Color(0xBBDC2626), bg);

                  final fileChar = String.fromCharCode('a'.codeUnitAt(0) + (sq.value & 7));
                  final rankChar = '${(sq.value >> 3) + 1}';

                  final canDrag = widget.interactive &&
                      piece != null &&
                      piece.color == widget.position.turn &&
                      (widget.playerSide == null || widget.playerSide == piece.color);

                  return DragTarget<Square>(
                    onWillAcceptWithDetails: (d) => _legalTargetsFrom(d.data).contains(sq),
                    onAcceptWithDetails: (d) {
                      setState(() => _selected = null);
                      widget.onMove?.call(NormalMove(from: d.data, to: sq));
                    },
                    builder: (context, _, __) {
                      return GestureDetector(
                        onTap: () => _handleSquareTap(sq),
                        child: Container(
                          width: sqSize,
                          height: sqSize,
                          color: bg,
                          child: Stack(
                            children: [
                              if (col == 0)
                                Positioned(
                                  left: 2,
                                  top: 1,
                                  child: Text(
                                    rankChar,
                                    style: TextStyle(
                                      fontSize: sqSize * 0.19,
                                      fontWeight: FontWeight.w700,
                                      color: isLight
                                          ? pal.dark.withValues(alpha: 0.85)
                                          : pal.light.withValues(alpha: 0.85),
                                    ),
                                  ),
                                ),
                              if (row == 7)
                                Positioned(
                                  right: 2,
                                  bottom: 1,
                                  child: Text(
                                    fileChar,
                                    style: TextStyle(
                                      fontSize: sqSize * 0.19,
                                      fontWeight: FontWeight.w700,
                                      color: isLight
                                          ? pal.dark.withValues(alpha: 0.85)
                                          : pal.light.withValues(alpha: 0.85),
                                    ),
                                  ),
                                ),
                              if (isLegal && piece == null)
                                Center(
                                  child: Container(
                                    width: sqSize * 0.27,
                                    height: sqSize * 0.27,
                                    decoration: BoxDecoration(
                                      color: pal.legalDot,
                                      shape: BoxShape.circle,
                                    ),
                                  ),
                                ),
                              if (isLegal && piece != null)
                                Center(
                                  child: Container(
                                    width: sqSize * 0.88,
                                    height: sqSize * 0.88,
                                    decoration: BoxDecoration(
                                      shape: BoxShape.circle,
                                      border: Border.all(color: pal.legalDot, width: 3.2),
                                    ),
                                  ),
                                ),
                              if (piece != null)
                                Center(
                                  child: canDrag
                                      ? Draggable<Square>(
                                          data: sq,
                                          onDragStarted: () => setState(() => _selected = sq),
                                          feedback: Material(
                                            color: Colors.transparent,
                                            child: Transform.scale(
                                              scale: 1.15,
                                              child: StauntonPiece(piece: piece, size: sqSize * 0.92),
                                            ),
                                          ),
                                          childWhenDragging: Opacity(
                                            opacity: 0.22,
                                            child: StauntonPiece(piece: piece, size: sqSize * 0.90),
                                          ),
                                          child: StauntonPiece(piece: piece, size: sqSize * 0.90),
                                        )
                                      : StauntonPiece(piece: piece, size: sqSize * 0.90),
                                ),
                            ],
                          ),
                        ),
                      );
                    },
                  );
                }),
              );
            }),
          ),
          if (widget.hintMove != null)
            IgnorePointer(
              child: CustomPaint(
                size: Size(widget.size, widget.size),
                painter: _ArrowPainter(
                  from: _squareCenter(widget.hintMove!.from, sqSize),
                  to: _squareCenter(widget.hintMove!.to, sqSize),
                  color: VajraColors.brassLight.withValues(alpha: 0.88),
                ),
              ),
            ),
          Positioned.fill(
            child: VajraStrikeOverlay(
              visible: widget.showStrike,
              label: widget.strikeLabel,
            ),
          ),
        ],
      ),
    );
  }
}

class _ArrowPainter extends CustomPainter {
  final Offset from;
  final Offset to;
  final Color color;
  _ArrowPainter({required this.from, required this.to, required this.color});

  @override
  void paint(Canvas canvas, Size size) {
    final paint = Paint()
      ..color = color
      ..strokeWidth = 5.5
      ..strokeCap = StrokeCap.round;

    final angle = atan2(to.dy - from.dy, to.dx - from.dx);
    const headLen = 15.0;
    final shaftEnd = Offset(
      to.dx - (headLen * 0.55) * cos(angle),
      to.dy - (headLen * 0.55) * sin(angle),
    );
    canvas.drawLine(from, shaftEnd, paint);

    final path = Path()
      ..moveTo(to.dx, to.dy)
      ..lineTo(to.dx - headLen * cos(angle - 0.45), to.dy - headLen * sin(angle - 0.45))
      ..lineTo(to.dx - headLen * cos(angle + 0.45), to.dy - headLen * sin(angle + 0.45))
      ..close();
    canvas.drawPath(path, Paint()..color = color);
  }

  @override
  bool shouldRepaint(covariant _ArrowPainter old) =>
      old.from != from || old.to != to || old.color != color;
}
