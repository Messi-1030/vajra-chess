import 'package:dartchess/dartchess.dart';
import 'package:flutter/material.dart';

class StauntonPiece extends StatelessWidget {
  final Piece piece;
  final double size;

  const StauntonPiece({super.key, required this.piece, required this.size});

  @override
  Widget build(BuildContext context) {
    return CustomPaint(
      size: Size.square(size),
      painter: _StauntonPainter(piece),
    );
  }
}

class _StauntonPainter extends CustomPainter {
  final Piece piece;
  _StauntonPainter(this.piece);

  @override
  void paint(Canvas canvas, Size size) {
    final s = size.width;
    final isWhite = piece.color == Side.white;

    final fillPaint = Paint()
      ..style = PaintingStyle.fill
      ..color = isWhite ? const Color(0xFFF9F7F1) : const Color(0xFF1B1F29);

    final strokePaint = Paint()
      ..style = PaintingStyle.stroke
      ..strokeWidth = (s * 0.048).clamp(1.2, 2.6)
      ..strokeJoin = StrokeJoin.round
      ..strokeCap = StrokeCap.round
      ..color = isWhite ? const Color(0xFF1A1D24) : const Color(0xFF0A0C10);

    final detailPaint = Paint()
      ..style = PaintingStyle.stroke
      ..strokeWidth = (s * 0.036).clamp(1.0, 2.0)
      ..strokeCap = StrokeCap.round
      ..color = isWhite ? const Color(0xFF2B3140) : const Color(0xFFD6D3C9);

    // Subtle ground shadow
    canvas.drawOval(
      Rect.fromCenter(center: Offset(s * 0.5, s * 0.89), width: s * 0.64, height: s * 0.11),
      Paint()..color = const Color(0x38000000),
    );

    switch (piece.role) {
      case Role.pawn:
        _drawPawn(canvas, s, fillPaint, strokePaint, detailPaint);
        break;
      case Role.rook:
        _drawRook(canvas, s, fillPaint, strokePaint, detailPaint);
        break;
      case Role.knight:
        _drawKnight(canvas, s, fillPaint, strokePaint, detailPaint);
        break;
      case Role.bishop:
        _drawBishop(canvas, s, fillPaint, strokePaint, detailPaint);
        break;
      case Role.queen:
        _drawQueen(canvas, s, fillPaint, strokePaint, detailPaint);
        break;
      case Role.king:
        _drawKing(canvas, s, fillPaint, strokePaint, detailPaint);
        break;
    }
  }

  void _drawBase(Canvas canvas, double s, Paint fill, Paint stroke) {
    final base = Path()
      ..moveTo(s * 0.22, s * 0.86)
      ..lineTo(s * 0.78, s * 0.86)
      ..lineTo(s * 0.74, s * 0.76)
      ..lineTo(s * 0.26, s * 0.76)
      ..close();
    canvas.drawPath(base, fill);
    canvas.drawPath(base, stroke);
  }

  void _drawPawn(Canvas canvas, double s, Paint fill, Paint stroke, Paint detail) {
    final body = Path()
      ..moveTo(s * 0.25, s * 0.86)
      ..lineTo(s * 0.75, s * 0.86)
      ..quadraticBezierTo(s * 0.72, s * 0.73, s * 0.60, s * 0.68)
      ..quadraticBezierTo(s * 0.57, s * 0.56, s * 0.60, s * 0.46)
      ..lineTo(s * 0.40, s * 0.46)
      ..quadraticBezierTo(s * 0.43, s * 0.56, s * 0.40, s * 0.68)
      ..quadraticBezierTo(s * 0.28, s * 0.73, s * 0.25, s * 0.86)
      ..close();
    canvas.drawPath(body, fill);
    canvas.drawPath(body, stroke);

    // Collar
    final collar = RRect.fromRectAndRadius(
      Rect.fromCenter(center: Offset(s * 0.5, s * 0.46), width: s * 0.28, height: s * 0.07),
      Radius.circular(s * 0.035),
    );
    canvas.drawRRect(collar, fill);
    canvas.drawRRect(collar, stroke);

    // Head
    canvas.drawCircle(Offset(s * 0.5, s * 0.31), s * 0.13, fill);
    canvas.drawCircle(Offset(s * 0.5, s * 0.31), s * 0.13, stroke);
    canvas.drawLine(Offset(s * 0.32, s * 0.79), Offset(s * 0.68, s * 0.79), detail);
  }

  void _drawRook(Canvas canvas, double s, Paint fill, Paint stroke, Paint detail) {
    final tower = Path()
      ..moveTo(s * 0.24, s * 0.86)
      ..lineTo(s * 0.76, s * 0.86)
      ..lineTo(s * 0.72, s * 0.74)
      ..lineTo(s * 0.66, s * 0.38)
      ..lineTo(s * 0.74, s * 0.32)
      ..lineTo(s * 0.74, s * 0.18)
      ..lineTo(s * 0.62, s * 0.18)
      ..lineTo(s * 0.62, s * 0.25)
      ..lineTo(s * 0.55, s * 0.25)
      ..lineTo(s * 0.55, s * 0.18)
      ..lineTo(s * 0.45, s * 0.18)
      ..lineTo(s * 0.45, s * 0.25)
      ..lineTo(s * 0.38, s * 0.25)
      ..lineTo(s * 0.38, s * 0.18)
      ..lineTo(s * 0.26, s * 0.18)
      ..lineTo(s * 0.26, s * 0.32)
      ..lineTo(s * 0.34, s * 0.38)
      ..lineTo(s * 0.28, s * 0.74)
      ..close();
    canvas.drawPath(tower, fill);
    canvas.drawPath(tower, stroke);
    canvas.drawLine(Offset(s * 0.34, s * 0.38), Offset(s * 0.66, s * 0.38), detail);
    canvas.drawLine(Offset(s * 0.30, s * 0.75), Offset(s * 0.70, s * 0.75), detail);
  }

  void _drawKnight(Canvas canvas, double s, Paint fill, Paint stroke, Paint detail) {
    final horse = Path()
      ..moveTo(s * 0.23, s * 0.86)
      ..lineTo(s * 0.77, s * 0.86)
      ..lineTo(s * 0.74, s * 0.74)
      ..cubicTo(s * 0.76, s * 0.52, s * 0.72, s * 0.26, s * 0.52, s * 0.18)
      ..lineTo(s * 0.48, s * 0.13)
      ..lineTo(s * 0.41, s * 0.21)
      ..cubicTo(s * 0.31, s * 0.26, s * 0.23, s * 0.38, s * 0.22, s * 0.47)
      ..quadraticBezierTo(s * 0.26, s * 0.53, s * 0.35, s * 0.50)
      ..quadraticBezierTo(s * 0.44, s * 0.45, s * 0.48, s * 0.44)
      ..cubicTo(s * 0.42, s * 0.56, s * 0.29, s * 0.64, s * 0.26, s * 0.74)
      ..close();
    canvas.drawPath(horse, fill);
    canvas.drawPath(horse, stroke);
    canvas.drawCircle(Offset(s * 0.38, s * 0.33), s * 0.025, Paint()..color = detail.color);
    canvas.drawLine(Offset(s * 0.28, s * 0.76), Offset(s * 0.72, s * 0.76), detail);
  }

  void _drawBishop(Canvas canvas, double s, Paint fill, Paint stroke, Paint detail) {
    _drawBase(canvas, s, fill, stroke);
    final mitre = Path()
      ..moveTo(s * 0.31, s * 0.76)
      ..cubicTo(s * 0.28, s * 0.54, s * 0.33, s * 0.32, s * 0.50, s * 0.20)
      ..cubicTo(s * 0.67, s * 0.32, s * 0.72, s * 0.54, s * 0.69, s * 0.76)
      ..close();
    canvas.drawPath(mitre, fill);
    canvas.drawPath(mitre, stroke);

    canvas.drawCircle(Offset(s * 0.5, s * 0.15), s * 0.055, fill);
    canvas.drawCircle(Offset(s * 0.5, s * 0.15), s * 0.055, stroke);
    // Classic bishop mitre slash + cross
    canvas.drawLine(Offset(s * 0.45, s * 0.46), Offset(s * 0.59, s * 0.33), detail);
    canvas.drawLine(Offset(s * 0.36, s * 0.67), Offset(s * 0.64, s * 0.67), detail);
  }

  void _drawQueen(Canvas canvas, double s, Paint fill, Paint stroke, Paint detail) {
    _drawBase(canvas, s, fill, stroke);
    final crown = Path()
      ..moveTo(s * 0.28, s * 0.76)
      ..lineTo(s * 0.18, s * 0.30)
      ..lineTo(s * 0.36, s * 0.52)
      ..lineTo(s * 0.40, s * 0.24)
      ..lineTo(s * 0.50, s * 0.48)
      ..lineTo(s * 0.60, s * 0.24)
      ..lineTo(s * 0.64, s * 0.52)
      ..lineTo(s * 0.82, s * 0.30)
      ..lineTo(s * 0.72, s * 0.76)
      ..close();
    canvas.drawPath(crown, fill);
    canvas.drawPath(crown, stroke);

    for (final pt in [
      Offset(s * 0.18, s * 0.26),
      Offset(s * 0.40, s * 0.20),
      Offset(s * 0.60, s * 0.20),
      Offset(s * 0.82, s * 0.26),
    ]) {
      canvas.drawCircle(pt, s * 0.042, fill);
      canvas.drawCircle(pt, s * 0.042, stroke);
    }
    canvas.drawLine(Offset(s * 0.31, s * 0.69), Offset(s * 0.69, s * 0.69), detail);
  }

  void _drawKing(Canvas canvas, double s, Paint fill, Paint stroke, Paint detail) {
    _drawBase(canvas, s, fill, stroke);
    // Cross
    canvas.drawLine(Offset(s * 0.50, s * 0.10), Offset(s * 0.50, s * 0.28), stroke);
    canvas.drawLine(Offset(s * 0.42, s * 0.16), Offset(s * 0.58, s * 0.16), stroke);

    // Dual lobes + central spire
    final body = Path()
      ..moveTo(s * 0.27, s * 0.76)
      ..cubicTo(s * 0.15, s * 0.50, s * 0.22, s * 0.30, s * 0.42, s * 0.34)
      ..quadraticBezierTo(s * 0.50, s * 0.24, s * 0.58, s * 0.34)
      ..cubicTo(s * 0.78, s * 0.30, s * 0.85, s * 0.50, s * 0.73, s * 0.76)
      ..close();
    canvas.drawPath(body, fill);
    canvas.drawPath(body, stroke);

    canvas.drawLine(Offset(s * 0.50, s * 0.34), Offset(s * 0.50, s * 0.68), detail);
    canvas.drawLine(Offset(s * 0.30, s * 0.69), Offset(s * 0.70, s * 0.69), detail);
  }

  @override
  bool shouldRepaint(covariant _StauntonPainter old) => old.piece != piece;
}
