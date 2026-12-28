import 'package:flutter/material.dart';
import '../theme/vajra_theme.dart';

class VajraStrikeOverlay extends StatelessWidget {
  final bool visible;
  final String label;

  const VajraStrikeOverlay({
    super.key,
    required this.visible,
    this.label = 'VAJRA STRIKE',
  });

  @override
  Widget build(BuildContext context) {
    return IgnorePointer(
      child: AnimatedOpacity(
        opacity: visible ? 1.0 : 0.0,
        duration: const Duration(milliseconds: 220),
        child: Container(
          decoration: BoxDecoration(
            borderRadius: BorderRadius.circular(12),
            gradient: RadialGradient(
              colors: [
                VajraColors.brassLight.withValues(alpha: 0.28),
                Colors.transparent,
              ],
            ),
            border: Border.all(color: VajraColors.brassLight.withValues(alpha: 0.8), width: 2),
          ),
          alignment: Alignment.center,
          child: Container(
            padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 7),
            decoration: BoxDecoration(
              color: VajraColors.bg.withValues(alpha: 0.9),
              borderRadius: BorderRadius.circular(10),
              border: Border.all(color: VajraColors.brass),
            ),
            child: Text(
              label,
              style: const TextStyle(
                color: VajraColors.brassLight,
                fontSize: 13,
                fontWeight: FontWeight.w900,
                letterSpacing: 1.6,
              ),
            ),
          ),
        ),
      ),
    );
  }
}
