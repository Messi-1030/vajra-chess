import 'package:flutter/material.dart';

import '../models/pantheon_card.dart';
import '../theme/vajra_theme.dart';
import 'pantheon_crest.dart';

class PantheonTcgCard extends StatefulWidget {
  final PantheonCard card;
  final bool unlocked;
  final bool isOpponent;
  final bool isAlly;
  final VoidCallback onTap;

  const PantheonTcgCard({
    super.key,
    required this.card,
    required this.unlocked,
    required this.isOpponent,
    required this.isAlly,
    required this.onTap,
  });

  @override
  State<PantheonTcgCard> createState() => _PantheonTcgCardState();
}

class _PantheonTcgCardState extends State<PantheonTcgCard>
    with SingleTickerProviderStateMixin {
  late final AnimationController _sheen;

  @override
  void initState() {
    super.initState();
    _sheen = AnimationController(
      vsync: this,
      duration: Duration(milliseconds: widget.card.rarity == CardRarity.mythic ? 2800 : 4200),
    )..repeat();
  }

  @override
  void dispose() {
    _sheen.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final c = widget.card;
    final accent = c.accentColor;

    return GestureDetector(
      onTap: widget.onTap,
      child: AnimatedBuilder(
        animation: _sheen,
        builder: (context, child) {
          final slide = _sheen.value * 2.6 - 0.8;
          return Container(
            decoration: BoxDecoration(
              borderRadius: BorderRadius.circular(18),
              gradient: LinearGradient(
                begin: Alignment.topLeft,
                end: Alignment.bottomRight,
                colors: widget.unlocked
                    ? [
                        accent.withValues(alpha: 0.72),
                        VajraColors.border,
                        accent.withValues(alpha: 0.45),
                      ]
                    : [VajraColors.border, const Color(0xFF1E2330)],
              ),
              boxShadow: widget.isOpponent || widget.isAlly
                  ? [BoxShadow(color: accent.withValues(alpha: 0.28), blurRadius: 14)]
                  : null,
            ),
            padding: const EdgeInsets.all(1.8),
            child: ClipRRect(
              borderRadius: BorderRadius.circular(16.5),
              child: Stack(
                children: [
                  Container(
                    color: VajraColors.card,
                    padding: const EdgeInsets.all(10),
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.start,
                      children: [
                        // Top TCG Header: Rarity + Power Rating
                        Row(
                          mainAxisAlignment: MainAxisAlignment.spaceBetween,
                          children: [
                            Text(
                              c.rarityLabel,
                              style: TextStyle(
                                fontSize: 9,
                                fontWeight: FontWeight.w800,
                                letterSpacing: 1.0,
                                color: widget.unlocked ? accent : VajraColors.muted,
                              ),
                            ),
                            Text(
                              'PWR ${c.powerRating}',
                              style: const TextStyle(
                                fontSize: 10,
                                fontWeight: FontWeight.w800,
                                color: VajraColors.ivory,
                              ),
                            ),
                          ],
                        ),
                        const SizedBox(height: 6),

                        // Framed Crest Artwork Window
                        Expanded(
                          child: Container(
                            width: double.infinity,
                            decoration: BoxDecoration(
                              borderRadius: BorderRadius.circular(12),
                              gradient: RadialGradient(
                                colors: [
                                  accent.withValues(alpha: widget.unlocked ? 0.22 : 0.06),
                                  VajraColors.bg,
                                ],
                              ),
                              border: Border.all(
                                color: accent.withValues(alpha: widget.unlocked ? 0.38 : 0.16),
                              ),
                            ),
                            child: Stack(
                              alignment: Alignment.center,
                              children: [
                                Opacity(
                                  opacity: widget.unlocked ? 1.0 : 0.35,
                                  child: PantheonCrest(
                                    cardId: c.id,
                                    color: accent,
                                    size: 56,
                                  ),
                                ),
                                if (!widget.unlocked)
                                  Container(
                                    padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 4),
                                    decoration: BoxDecoration(
                                      color: VajraColors.bg.withValues(alpha: 0.88),
                                      borderRadius: BorderRadius.circular(8),
                                      border: Border.all(color: VajraColors.border),
                                    ),
                                    child: Text(
                                      '${c.unlockXpCost} XP',
                                      style: const TextStyle(
                                        fontSize: 10,
                                        fontWeight: FontWeight.w800,
                                        color: VajraColors.brassLight,
                                      ),
                                    ),
                                  ),
                                if (widget.isOpponent || widget.isAlly)
                                  Positioned(
                                    top: 6,
                                    right: 6,
                                    child: Container(
                                      padding: const EdgeInsets.symmetric(horizontal: 6, vertical: 2),
                                      decoration: BoxDecoration(
                                        color: widget.isOpponent ? VajraColors.brass : VajraColors.steel,
                                        borderRadius: BorderRadius.circular(5),
                                      ),
                                      child: Text(
                                        widget.isOpponent ? 'RIVAL' : 'ALLY',
                                        style: const TextStyle(
                                          fontSize: 8,
                                          fontWeight: FontWeight.w900,
                                          color: VajraColors.bg,
                                        ),
                                      ),
                                    ),
                                  ),
                              ],
                            ),
                          ),
                        ),
                        const SizedBox(height: 8),

                        // Card Name + Archetype
                        Text(
                          c.name.replaceFirst('Vajra ', ''),
                          maxLines: 1,
                          overflow: TextOverflow.ellipsis,
                          style: const TextStyle(
                            fontSize: 13,
                            fontWeight: FontWeight.w800,
                            color: VajraColors.ivory,
                          ),
                        ),
                        Text(
                          c.personality.archetype,
                          maxLines: 1,
                          overflow: TextOverflow.ellipsis,
                          style: const TextStyle(fontSize: 10, color: VajraColors.muted),
                        ),
                        const SizedBox(height: 6),

                        // 4 Compact Stat Chips
                        Row(
                          mainAxisAlignment: MainAxisAlignment.spaceBetween,
                          children: [
                            _Pip('OPN', c.openingStat),
                            _Pip('TAC', c.tacticsStat),
                            _Pip('PRM', c.promotionStat),
                            _Pip('END', c.endgameStat),
                          ],
                        ),
                      ],
                    ),
                  ),

                  // Foil Diagonal Shimmer Overlay (for unlocked Epic/Legendary/Mythic)
                  if (widget.unlocked && c.rarity != CardRarity.rare)
                    Positioned.fill(
                      child: IgnorePointer(
                        child: DecoratedBox(
                          decoration: BoxDecoration(
                            gradient: LinearGradient(
                              begin: Alignment(slide - 0.5, -1.0),
                              end: Alignment(slide + 0.5, 1.0),
                              colors: [
                                Colors.transparent,
                                accent.withValues(alpha: c.rarity == CardRarity.mythic ? 0.16 : 0.09),
                                Colors.white.withValues(alpha: 0.06),
                                Colors.transparent,
                              ],
                            ),
                          ),
                        ),
                      ),
                    ),
                ],
              ),
            ),
          );
        },
      ),
    );
  }
}

class _Pip extends StatelessWidget {
  final String label;
  final int val;
  const _Pip(this.label, this.val);

  @override
  Widget build(BuildContext context) {
    return Column(
      children: [
        Text(label, style: const TextStyle(fontSize: 8, color: VajraColors.muted, fontWeight: FontWeight.w700)),
        Text('$val', style: const TextStyle(fontSize: 10, color: VajraColors.ivory, fontWeight: FontWeight.w800)),
      ],
    );
  }
}
