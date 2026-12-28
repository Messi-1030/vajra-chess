import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../engine/vajra_native_engine.dart';
import '../state/app_state.dart';
import '../theme/vajra_theme.dart';

class ProfileScreen extends ConsumerWidget {
  const ProfileScreen({super.key});

  @override
  Widget build(BuildContext context, WidgetRef ref) {
    final app = ref.watch(appStateProvider);
    final notifier = ref.read(appStateProvider.notifier);
    final engine = VajraEngineService.instance;

    return ListView(
      padding: const EdgeInsets.fromLTRB(14, 12, 14, 24),
      children: [
        Container(
          padding: const EdgeInsets.all(16),
          decoration: BoxDecoration(
            color: VajraColors.surface,
            borderRadius: BorderRadius.circular(16),
            border: Border.all(color: VajraColors.border),
          ),
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Row(
                mainAxisAlignment: MainAxisAlignment.spaceBetween,
                children: [
                  const Text('Trainer Profile', style: TextStyle(fontSize: 16, fontWeight: FontWeight.w800)),
                  Text('${app.xp} XP', style: const TextStyle(color: VajraColors.brassLight, fontWeight: FontWeight.w900, fontSize: 15)),
                ],
              ),
              const SizedBox(height: 12),
              Row(
                mainAxisAlignment: MainAxisAlignment.spaceAround,
                children: [
                  _MiniStat(label: 'WINS', value: '${app.wins}', color: VajraColors.sage),
                  _MiniStat(label: 'DRAWS', value: '${app.draws}', color: VajraColors.brassLight),
                  _MiniStat(label: 'LOSSES', value: '${app.losses}', color: VajraColors.crimson),
                  _MiniStat(label: 'CARDS', value: '${app.unlockedIds.length}/8', color: VajraColors.steel),
                ],
              ),
            ],
          ),
        ),
        const SizedBox(height: 12),
        ListTile(
          tileColor: VajraColors.surface,
          shape: RoundedRectangleBorder(
            borderRadius: BorderRadius.circular(14),
            side: const BorderSide(color: VajraColors.border),
          ),
          leading: const Icon(Icons.memory, color: VajraColors.brassLight),
          title: const Text('Vajra Engine Core', style: TextStyle(fontWeight: FontWeight.w700)),
          subtitle: Text(
            engine.isNativeAvailable
                ? (engine.isNnueLoaded
                    ? 'Native libvajra.so · ME1NNUE6 Weights Active'
                    : 'Native libvajra.so Ready (drop .bin into assets/models/)')
                : 'Built-in Tactical Engine Active',
            style: const TextStyle(fontSize: 12, color: VajraColors.muted),
          ),
        ),
        const SizedBox(height: 14),
        const Text('BOARD STYLE', style: TextStyle(color: VajraColors.brassLight, fontSize: 11, fontWeight: FontWeight.w800, letterSpacing: 1.0)),
        const SizedBox(height: 8),
        Wrap(
          spacing: 8,
          children: VajraBoardTheme.values
              .map((t) => ChoiceChip(
                    label: Text(t.label),
                    selected: app.boardTheme == t,
                    onSelected: (_) => notifier.setBoardTheme(t),
                  ))
              .toList(),
        ),
        const SizedBox(height: 14),
        const Text('TIME CONTROL', style: TextStyle(color: VajraColors.brassLight, fontSize: 11, fontWeight: FontWeight.w800, letterSpacing: 1.0)),
        const SizedBox(height: 8),
        Wrap(
          spacing: 8,
          children: TimeControlPreset.values
              .map((tc) => ChoiceChip(
                    label: Text(tc.label),
                    selected: app.timeControl == tc,
                    onSelected: (_) => notifier.setTimeControl(tc),
                  ))
              .toList(),
        ),
        const SizedBox(height: 14),
        SwitchListTile(
          tileColor: VajraColors.surface,
          shape: RoundedRectangleBorder(
            borderRadius: BorderRadius.circular(14),
            side: const BorderSide(color: VajraColors.border),
          ),
          title: const Text('Vajra Strike Effects', style: TextStyle(fontWeight: FontWeight.w700)),
          value: app.strikesEnabled,
          onChanged: notifier.setStrikes,
        ),
        const SizedBox(height: 8),
        SwitchListTile(
          tileColor: VajraColors.surface,
          shape: RoundedRectangleBorder(
            borderRadius: BorderRadius.circular(14),
            side: const BorderSide(color: VajraColors.border),
          ),
          title: const Text('Haptic Feedback', style: TextStyle(fontWeight: FontWeight.w700)),
          value: app.hapticsEnabled,
          onChanged: notifier.setHaptics,
        ),
      ],
    );
  }
}

class _MiniStat extends StatelessWidget {
  final String label;
  final String value;
  final Color color;
  const _MiniStat({required this.label, required this.value, required this.color});

  @override
  Widget build(BuildContext context) {
    return Column(
      children: [
        Text(value, style: TextStyle(fontSize: 18, fontWeight: FontWeight.w900, color: color)),
        Text(label, style: const TextStyle(fontSize: 10, color: VajraColors.muted, fontWeight: FontWeight.w700)),
      ],
    );
  }
}
