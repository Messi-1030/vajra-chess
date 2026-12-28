import 'package:flutter/material.dart';

class VajraColors {
  static const bg = Color(0xFF0E1015);
  static const surface = Color(0xFF161922);
  static const card = Color(0xFF1C202B);
  static const border = Color(0xFF2B3140);
  static const brass = Color(0xFFD9A441);
  static const brassLight = Color(0xFFF3CF7A);
  static const steel = Color(0xFF7CA4C7);
  static const amethyst = Color(0xFF9F7AEA);
  static const sage = Color(0xFF4ADE80);
  static const crimson = Color(0xFFE05A5A);
  static const ivory = Color(0xFFF4F3EE);
  static const muted = Color(0xFF9199A8);
}

enum VajraBoardTheme { walnutCream, slateIvory, tournamentGreen }

class BoardPalette {
  final Color light;
  final Color dark;
  final Color lastMove;
  final Color selected;
  final Color legalDot;

  const BoardPalette({
    required this.light,
    required this.dark,
    required this.lastMove,
    required this.selected,
    required this.legalDot,
  });
}

extension VajraBoardThemeX on VajraBoardTheme {
  String get label {
    switch (this) {
      case VajraBoardTheme.walnutCream:
        return 'Walnut & Cream';
      case VajraBoardTheme.slateIvory:
        return 'Matte Slate';
      case VajraBoardTheme.tournamentGreen:
        return 'Tournament';
    }
  }

  BoardPalette get palette {
    switch (this) {
      case VajraBoardTheme.walnutCream:
        return const BoardPalette(
          light: Color(0xFFEDE2CE),
          dark: Color(0xFF8C6245),
          lastMove: Color(0x7AD9A441),
          selected: Color(0x8838BDF8),
          legalDot: Color(0x991C202B),
        );
      case VajraBoardTheme.slateIvory:
        return const BoardPalette(
          light: Color(0xFFDCD9D0),
          dark: Color(0xFF525D6E),
          lastMove: Color(0x80D9A441),
          selected: Color(0x8860A5FA),
          legalDot: Color(0x990E1015),
        );
      case VajraBoardTheme.tournamentGreen:
        return const BoardPalette(
          light: Color(0xFFEEEED2),
          dark: Color(0xFF5F8A56),
          lastMove: Color(0x80EAB308),
          selected: Color(0x8838BDF8),
          legalDot: Color(0x99142616),
        );
    }
  }
}

ThemeData buildVajraTheme() {
  return ThemeData(
    useMaterial3: true,
    brightness: Brightness.dark,
    scaffoldBackgroundColor: VajraColors.bg,
    colorScheme: const ColorScheme.dark(
      primary: VajraColors.brass,
      secondary: VajraColors.steel,
      surface: VajraColors.surface,
      onPrimary: VajraColors.bg,
      onSurface: VajraColors.ivory,
    ),
    appBarTheme: const AppBarTheme(
      backgroundColor: VajraColors.bg,
      foregroundColor: VajraColors.ivory,
      elevation: 0,
      centerTitle: false,
    ),
    navigationBarTheme: NavigationBarThemeData(
      backgroundColor: VajraColors.surface,
      indicatorColor: VajraColors.brass.withValues(alpha: 0.16),
      labelTextStyle: WidgetStateProperty.resolveWith((states) {
        final selected = states.contains(WidgetState.selected);
        return TextStyle(
          fontSize: 11,
          fontWeight: selected ? FontWeight.w700 : FontWeight.w500,
          color: selected ? VajraColors.brassLight : VajraColors.muted,
        );
      }),
    ),
  );
}
