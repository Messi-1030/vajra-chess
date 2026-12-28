import 'dart:math';
import 'package:flutter/material.dart';

class PantheonCrest extends StatelessWidget {
  final String cardId;
  final Color color;
  final double size;

  const PantheonCrest({
    super.key,
    required this.cardId,
    required this.color,
    this.size = 44,
  });

  @override
  Widget build(BuildContext context) {
    return CustomPaint(
      size: Size.square(size),
      painter: _CrestPainter(cardId, color),
    );
  }
}

class _CrestPainter extends CustomPainter {
  final String id;
  final Color color;
  _CrestPainter(this.id, this.color);

  @override
  void paint(Canvas canvas, Size size) {
    final s = size.width;
    final c = Offset(s / 2, s / 2);

    final stroke = Paint()
      ..color = color
      ..style = PaintingStyle.stroke
      ..strokeWidth = (s * 0.065).clamp(1.6, 3.2)
      ..strokeCap = StrokeCap.round
      ..strokeJoin = StrokeJoin.round;

    final fill = Paint()
      ..color = color.withValues(alpha: 0.20)
      ..style = PaintingStyle.fill;

    // Subtle hexagonal sigil frame
    final hex = Path();
    for (int i = 0; i < 6; i++) {
      final a = (i * 60 - 90) * pi / 180;
      final pt = Offset(c.dx + s * 0.44 * cos(a), c.dy + s * 0.44 * sin(a));
      if (i == 0) hex.moveTo(pt.dx, pt.dy);
      else hex.lineTo(pt.dx, pt.dy);
    }
    hex.close();
    canvas.drawPath(hex, fill);
    canvas.drawPath(hex, Paint()
      ..color = color.withValues(alpha: 0.55)
      ..style = PaintingStyle.stroke
      ..strokeWidth = 1.2);

    switch (id) {
      case 'kodaanda_maha':
        // Imperial Tri-Bow + Crown
        final arc = Path()
          ..moveTo(s * 0.30, s * 0.72)
          ..quadraticBezierTo(s * 0.75, s * 0.50, s * 0.30, s * 0.28);
        canvas.drawPath(arc, stroke);
        canvas.drawLine(Offset(s * 0.24, s * 0.50), Offset(s * 0.76, s * 0.50), stroke);
        canvas.drawLine(Offset(s * 0.64, s * 0.40), Offset(s * 0.76, s * 0.50), stroke);
        canvas.drawLine(Offset(s * 0.64, s * 0.60), Offset(s * 0.76, s * 0.50), stroke);
        break;
      case 'indra':
        // Vajra Double Thunderbolt
        final bolt = Path()
          ..moveTo(s * 0.56, s * 0.20)
          ..lineTo(s * 0.34, s * 0.52)
          ..lineTo(s * 0.50, s * 0.52)
          ..lineTo(s * 0.44, s * 0.80)
          ..lineTo(s * 0.66, s * 0.48)
          ..lineTo(s * 0.50, s * 0.48)
          ..close();
        canvas.drawPath(bolt, Paint()..color = color);
        break;
      case 'dhanusha':
        // Celestial Crescent Bow
        final bow = Path()
          ..moveTo(s * 0.32, s * 0.74)
          ..quadraticBezierTo(s * 0.22, s * 0.50, s * 0.32, s * 0.26)
          ..lineTo(s * 0.70, s * 0.50)
          ..close();
        canvas.drawPath(bow, stroke);
        break;
      case 'skanda':
        // Trishul Trident
        canvas.drawLine(Offset(s * 0.50, s * 0.22), Offset(s * 0.50, s * 0.78), stroke);
        final prongs = Path()
          ..moveTo(s * 0.30, s * 0.28)
          ..quadraticBezierTo(s * 0.30, s * 0.50, s * 0.50, s * 0.50)
          ..quadraticBezierTo(s * 0.70, s * 0.50, s * 0.70, s * 0.28);
        canvas.drawPath(prongs, stroke);
        break;
      case 'sthira':
        // Aegis Shield
        final shield = Path()
          ..moveTo(s * 0.50, s * 0.22)
          ..lineTo(s * 0.72, s * 0.32)
          ..lineTo(s * 0.68, s * 0.58)
          ..lineTo(s * 0.50, s * 0.78)
          ..lineTo(s * 0.32, s * 0.58)
          ..lineTo(s * 0.28, s * 0.32)
          ..close();
        canvas.drawPath(shield, stroke);
        canvas.drawLine(Offset(s * 0.50, s * 0.32), Offset(s * 0.50, s * 0.68), stroke);
        break;
      case 'sangam_v6':
        // Twin Interlocked Rings
        canvas.drawCircle(Offset(s * 0.42, s * 0.50), s * 0.16, stroke);
        canvas.drawCircle(Offset(s * 0.58, s * 0.50), s * 0.16, stroke);
        break;
      case 'prachanda':
        // Diagonal Spearhead
        canvas.drawLine(Offset(s * 0.28, s * 0.72), Offset(s * 0.72, s * 0.28), stroke);
        final tip = Path()
          ..moveTo(s * 0.52, s * 0.28)
          ..lineTo(s * 0.72, s * 0.28)
          ..lineTo(s * 0.72, s * 0.48);
        canvas.drawPath(tip, stroke);
        break;
      default:
        // Siddhi Diamond Prism
        final d = Path()
          ..moveTo(s * 0.50, s * 0.22)
          ..lineTo(s * 0.74, s * 0.50)
          ..lineTo(s * 0.50, s * 0.78)
          ..lineTo(s * 0.26, s * 0.50)
          ..close();
        canvas.drawPath(d, stroke);
    }
  }

  @override
  bool shouldRepaint(covariant _CrestPainter old) => old.id != id || old.color != color;
}
