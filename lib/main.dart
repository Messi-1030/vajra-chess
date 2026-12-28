import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import 'screens/clash_screen.dart';
import 'screens/pantheon_screen.dart';
import 'screens/play_screen.dart';
import 'screens/profile_screen.dart';
import 'state/app_state.dart';
import 'theme/vajra_theme.dart';
import 'widgets/pantheon_crest.dart';

void main() {
  WidgetsFlutterBinding.ensureInitialized();
  runApp(const ProviderScope(child: VajraChessApp()));
}

class VajraChessApp extends StatelessWidget {
  const VajraChessApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'Vajra Chess',
      debugShowCheckedModeBanner: false,
      theme: buildVajraTheme(),
      home: const VajraHomeShell(),
    );
  }
}

class VajraHomeShell extends ConsumerWidget {
  const VajraHomeShell({super.key});

  @override
  Widget build(BuildContext context, WidgetRef ref) {
    final app = ref.watch(appStateProvider);
    final notifier = ref.read(appStateProvider.notifier);

    const pages = [
      PlayScreen(),
      PantheonScreen(),
      ClashScreen(),
      ProfileScreen(),
    ];

    return Scaffold(
      appBar: AppBar(
        title: const Row(
          children: [
            PantheonCrest(cardId: 'indra', color: VajraColors.brassLight, size: 28),
            SizedBox(width: 9),
            Text(
              'VAJRA CHESS',
              style: TextStyle(fontWeight: FontWeight.w900, letterSpacing: 1.2, fontSize: 16),
            ),
          ],
        ),
        actions: [
          Container(
            margin: const EdgeInsets.only(right: 14),
            padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 5),
            decoration: BoxDecoration(
              color: VajraColors.surface,
              borderRadius: BorderRadius.circular(10),
              border: Border.all(color: VajraColors.brass.withValues(alpha: 0.4)),
            ),
            child: Text(
              '${app.xp} XP',
              style: const TextStyle(color: VajraColors.brassLight, fontWeight: FontWeight.w800, fontSize: 12),
            ),
          ),
        ],
      ),
      body: IndexedStack(index: app.activeTabIndex, children: pages),
      bottomNavigationBar: NavigationBar(
        selectedIndex: app.activeTabIndex,
        onDestinationSelected: notifier.setTab,
        destinations: const [
          NavigationDestination(
            icon: Icon(Icons.grid_on_outlined),
            selectedIcon: Icon(Icons.grid_on, color: VajraColors.brassLight),
            label: 'Play',
          ),
          NavigationDestination(
            icon: Icon(Icons.style_outlined),
            selectedIcon: Icon(Icons.style, color: VajraColors.brassLight),
            label: 'Pantheon',
          ),
          NavigationDestination(
            icon: Icon(Icons.bolt_outlined),
            selectedIcon: Icon(Icons.bolt, color: VajraColors.brassLight),
            label: 'Clash',
          ),
          NavigationDestination(
            icon: Icon(Icons.person_outline),
            selectedIcon: Icon(Icons.person, color: VajraColors.brassLight),
            label: 'Profile',
          ),
        ],
      ),
    );
  }
}
