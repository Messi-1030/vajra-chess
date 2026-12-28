import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../models/pantheon_card.dart';
import '../state/app_state.dart';
import '../theme/vajra_theme.dart';
import '../widgets/pantheon_crest.dart';
import '../widgets/tcg_card.dart';

class PantheonScreen extends ConsumerWidget {
  const PantheonScreen({super.key});

  void _openCardInspector(BuildContext context, WidgetRef ref, PantheonCard card) {
    showModalBottomSheet<void>(
      context: context,
      backgroundColor: VajraColors.surface,
      shape: const RoundedRectangleBorder(
        borderRadius: BorderRadius.vertical(top: Radius.circular(24)),
      ),
      builder: (ctx) {
        return Consumer(
          builder: (context, ref, _) {
            final app = ref.watch(appStateProvider);
            final notifier = ref.read(appStateProvider.notifier);
            final unlocked = app.unlockedIds.contains(card.id);
            final isAlly = app.activeAllyId == card.id;

            return Padding(
              padding: const EdgeInsets.fromLTRB(20, 18, 20, 26),
              child: Column(
                mainAxisSize: MainAxisSize.min,
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Row(
                    children: [
                      PantheonCrest(cardId: card.id, color: card.accentColor, size: 54),
                      const SizedBox(width: 14),
                      Expanded(
                        child: Column(
                          crossAxisAlignment: CrossAxisAlignment.start,
                          children: [
                            Text(
                              card.rarityLabel,
                              style: TextStyle(
                                fontSize: 10,
                                fontWeight: FontWeight.w800,
                                letterSpacing: 1.2,
                                color: card.accentColor,
                              ),
                            ),
                            Text(
                              card.name,
                              style: const TextStyle(fontSize: 18, fontWeight: FontWeight.w800),
                            ),
                            Text(
                              card.subtitle,
                              style: const TextStyle(fontSize: 12, color: VajraColors.muted),
                            ),
                          ],
                        ),
                      ),
                    ],
                  ),
                  const SizedBox(height: 14),
                  Container(
                    width: double.infinity,
                    padding: const EdgeInsets.all(12),
                    decoration: BoxDecoration(
                      color: VajraColors.card,
                      borderRadius: BorderRadius.circular(12),
                      border: Border.all(color: VajraColors.border),
                    ),
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.start,
                      children: [
                        Text(
                          'ABILITY · ${card.personality.signatureAbility.toUpperCase()}',
                          style: TextStyle(fontSize: 10, fontWeight: FontWeight.w800, color: card.accentColor),
                        ),
                        const SizedBox(height: 4),
                        Text(
                          card.personality.playstyleSummary,
                          style: const TextStyle(fontSize: 12, color: VajraColors.ivory),
                        ),
                        const SizedBox(height: 6),
                        Text(
                          card.labMetricBadge,
                          style: const TextStyle(fontSize: 11, color: VajraColors.muted, fontWeight: FontWeight.w600),
                        ),
                      ],
                    ),
                  ),
                  const SizedBox(height: 16),
                  if (unlocked)
                    Row(
                      children: [
                        Expanded(
                          child: FilledButton(
                            onPressed: () {
                              Navigator.of(ctx).pop();
                              notifier.battleCard(card.id);
                            },
                            style: FilledButton.styleFrom(
                              backgroundColor: VajraColors.brass,
                              foregroundColor: VajraColors.bg,
                              padding: const EdgeInsets.symmetric(vertical: 13),
                            ),
                            child: const Text('Battle Rival', style: TextStyle(fontWeight: FontWeight.w800)),
                          ),
                        ),
                        const SizedBox(width: 10),
                        Expanded(
                          child: OutlinedButton(
                            onPressed: () {
                              notifier.equipAlly(card.id);
                              Navigator.of(ctx).pop();
                              ScaffoldMessenger.of(context).showSnackBar(
                                SnackBar(content: Text('${card.name} equipped as Active Ally')),
                              );
                            },
                            style: OutlinedButton.styleFrom(
                              side: BorderSide(color: isAlly ? VajraColors.sage : VajraColors.border),
                              padding: const EdgeInsets.symmetric(vertical: 13),
                            ),
                            child: Text(
                              isAlly ? 'Equipped Ally' : 'Equip as Ally',
                              style: TextStyle(
                                color: isAlly ? VajraColors.sage : VajraColors.ivory,
                                fontWeight: FontWeight.w700,
                              ),
                            ),
                          ),
                        ),
                      ],
                    )
                  else
                    SizedBox(
                      width: double.infinity,
                      child: FilledButton(
                        onPressed: () {
                          final ok = notifier.unlockCard(card);
                          Navigator.of(ctx).pop();
                          ScaffoldMessenger.of(context).showSnackBar(
                            SnackBar(
                              content: Text(
                                ok
                                    ? 'Unlocked ${card.name}!'
                                    : 'Need ${card.unlockXpCost} XP to unlock ${card.name}.',
                              ),
                            ),
                          );
                        },
                        child: Text('Unlock Card · ${card.unlockXpCost} XP'),
                      ),
                    ),
                ],
              ),
            );
          },
        );
      },
    );
  }

  @override
  Widget build(BuildContext context, WidgetRef ref) {
    final app = ref.watch(appStateProvider);

    return CustomScrollView(
      slivers: [
        SliverPadding(
          padding: const EdgeInsets.fromLTRB(14, 10, 14, 6),
          sliver: SliverToBoxAdapter(
            child: Row(
              mainAxisAlignment: MainAxisAlignment.spaceBetween,
              children: [
                const Text(
                  'PANTHEON BINDER',
                  style: TextStyle(
                    fontSize: 12,
                    fontWeight: FontWeight.w800,
                    letterSpacing: 1.4,
                    color: VajraColors.brassLight,
                  ),
                ),
                Text(
                  '${app.unlockedIds.length}/${curatedPantheonRoster.length} Collected',
                  style: const TextStyle(fontSize: 12, color: VajraColors.muted),
                ),
              ],
            ),
          ),
        ),
        SliverPadding(
          padding: const EdgeInsets.fromLTRB(14, 6, 14, 24),
          sliver: SliverGrid(
            gridDelegate: const SliverGridDelegateWithFixedCrossAxisCount(
              crossAxisCount: 2,
              mainAxisSpacing: 12,
              crossAxisSpacing: 12,
              childAspectRatio: 0.72,
            ),
            delegate: SliverChildBuilderDelegate(
              (context, i) {
                final card = curatedPantheonRoster[i];
                return PantheonTcgCard(
                  card: card,
                  unlocked: app.unlockedIds.contains(card.id),
                  isOpponent: app.selectedOpponentId == card.id,
                  isAlly: app.activeAllyId == card.id,
                  onTap: () => _openCardInspector(context, ref, card),
                );
              },
              childCount: curatedPantheonRoster.length,
            ),
          ),
        ),
      ],
    );
  }
}
