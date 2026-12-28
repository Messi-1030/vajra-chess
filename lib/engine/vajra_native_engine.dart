import 'dart:async';
import 'dart:convert';
import 'dart:ffi';
import 'dart:io';
import 'dart:isolate';
import 'dart:math';

import 'package:dartchess/dartchess.dart' hide File;
import 'package:ffi/ffi.dart';
import 'package:flutter/services.dart';
import 'package:path_provider/path_provider.dart';

import '../models/pantheon_card.dart';

class EngineSearchOutput {
  final String uciMove;
  final int evalCpWhite;
  final int depth;
  final int nodes;
  final String pv;
  final bool usedNativeNnue;
  final bool usedNativeLib;

  const EngineSearchOutput({
    required this.uciMove,
    required this.evalCpWhite,
    required this.depth,
    required this.nodes,
    required this.pv,
    required this.usedNativeNnue,
    required this.usedNativeLib,
  });
}

typedef _VajraInitC = Int32 Function(Int32 threads);
typedef _VajraInitDart = int Function(int threads);

typedef _VajraLoadModelC = Int32 Function(Pointer<Utf8> path);
typedef _VajraLoadModelDart = int Function(Pointer<Utf8> path);

typedef _VajraSearchFenC = Pointer<Utf8> Function(
  Pointer<Utf8> fen,
  Int32 movetimeMs,
  Int32 maxDepth,
);
typedef _VajraSearchFenDart = Pointer<Utf8> Function(
  Pointer<Utf8> fen,
  int movetimeMs,
  int maxDepth,
);

typedef _VajraFreeStrC = Void Function(Pointer<Utf8> ptr);
typedef _VajraFreeStrDart = void Function(Pointer<Utf8> ptr);

class _WorkerRequest {
  final String fen;
  final String? modelPath;
  final int moveTimeMs;
  final int maxDepth;
  final int fallbackDepth;
  final double aggression;
  final double pawnBias;
  final SendPort replyPort;

  const _WorkerRequest({
    required this.fen,
    required this.modelPath,
    required this.moveTimeMs,
    required this.maxDepth,
    required this.fallbackDepth,
    required this.aggression,
    required this.pawnBias,
    required this.replyPort,
  });
}

void _engineWorkerEntry(SendPort mainSendPort) {
  final receivePort = ReceivePort();
  mainSendPort.send(receivePort.sendPort);

  DynamicLibrary? lib;
  _VajraInitDart? initFn;
  _VajraLoadModelDart? loadFn;
  _VajraSearchFenDart? searchFn;
  _VajraFreeStrDart? freeFn;
  bool nativeReady = false;

  try {
    if (Platform.isAndroid || Platform.isLinux) {
      lib = DynamicLibrary.open('libvajra.so');
      initFn = lib.lookupFunction<_VajraInitC, _VajraInitDart>('vajra_init');
      loadFn = lib.lookupFunction<_VajraLoadModelC, _VajraLoadModelDart>('vajra_load_model');
      searchFn = lib.lookupFunction<_VajraSearchFenC, _VajraSearchFenDart>('vajra_search_fen');
      freeFn = lib.lookupFunction<_VajraFreeStrC, _VajraFreeStrDart>('vajra_free_str');
      initFn(2);
      nativeReady = true;
    }
  } catch (_) {
    nativeReady = false;
  }

  receivePort.listen((dynamic message) {
    if (message is! _WorkerRequest) return;

    EngineSearchOutput? out;
    if (nativeReady && searchFn != null && freeFn != null && loadFn != null) {
      try {
        if (message.modelPath != null && message.modelPath!.isNotEmpty) {
          final pPtr = message.modelPath!.toNativeUtf8();
          try {
            loadFn(pPtr);
          } finally {
            calloc.free(pPtr);
          }
        }
        final fenPtr = message.fen.toNativeUtf8();
        Pointer<Utf8> resPtr = nullptr;
        try {
          resPtr = searchFn(fenPtr, message.moveTimeMs, message.maxDepth);
          if (resPtr != nullptr) {
            final raw = resPtr.toDartString();
            final map = jsonDecode(raw) as Map<String, dynamic>;
            final mv = (map['move'] as String?) ?? '';
            if (mv.isNotEmpty) {
              out = EngineSearchOutput(
                uciMove: mv,
                evalCpWhite: (map['cp'] as num?)?.toInt() ?? 0,
                depth: (map['depth'] as num?)?.toInt() ?? 1,
                nodes: (map['nodes'] as num?)?.toInt() ?? 1,
                pv: (map['pv'] as String?) ?? '',
                usedNativeNnue: (map['nnue'] as bool?) ?? false,
                usedNativeLib: true,
              );
            }
          }
        } finally {
          if (resPtr != nullptr) freeFn(resPtr);
          calloc.free(fenPtr);
        }
      } catch (_) {
        out = null;
      }
    }

    out ??= _runDartFallbackSearch(
      fen: message.fen,
      depth: message.fallbackDepth,
      aggression: message.aggression,
      pawnBias: message.pawnBias,
    );

    message.replyPort.send(out);
  });
}

class VajraEngineService {
  static final VajraEngineService instance = VajraEngineService._();
  VajraEngineService._();

  SendPort? _workerSendPort;
  Completer<SendPort>? _starting;
  bool _nativeAvailable = false;
  bool _nnueLoaded = false;
  String? _activeModelPath;
  final Map<String, String?> _modelCache = {};

  bool get isNativeAvailable => _nativeAvailable;
  bool get isNnueLoaded => _nnueLoaded;

  Future<SendPort> _ensureWorker() async {
    if (_workerSendPort != null) return _workerSendPort!;
    if (_starting != null) return _starting!.future;

    _starting = Completer<SendPort>();
    final handshake = ReceivePort();
    await Isolate.spawn(_engineWorkerEntry, handshake.sendPort);
    final port = await handshake.first as SendPort;
    handshake.close();
    _workerSendPort = port;
    _starting!.complete(port);
    return port;
  }

  Future<String?> _extractModelAssetAtomic(String modelFile) async {
    if (_modelCache.containsKey(modelFile)) return _modelCache[modelFile];
    try {
      final dir = await getApplicationDocumentsDirectory();
      final outFile = File('${dir.path}/$modelFile');
      if (await outFile.exists() && await outFile.length() > 1024 * 1024) {
        _modelCache[modelFile] = outFile.path;
        return outFile.path;
      }
      final data = await rootBundle.load('assets/models/$modelFile');
      final tmpFile = File('${dir.path}/$modelFile.tmp');
      await tmpFile.writeAsBytes(
        data.buffer.asUint8List(data.offsetInBytes, data.lengthInBytes),
        flush: true,
      );
      await tmpFile.rename(outFile.path);
      _modelCache[modelFile] = outFile.path;
      return outFile.path;
    } catch (_) {
      _modelCache[modelFile] = null;
      return null;
    }
  }

  Future<EngineSearchOutput> search({
    required String fen,
    required PantheonCard card,
    int? overrideMoveTimeMs,
    int? overrideFallbackDepth,
  }) async {
    final port = await _ensureWorker();
    _activeModelPath = await _extractModelAssetAtomic(card.modelFile);

    final reply = ReceivePort();
    port.send(_WorkerRequest(
      fen: fen,
      modelPath: _activeModelPath,
      moveTimeMs: overrideMoveTimeMs ?? card.personality.defaultMoveTimeMs,
      maxDepth: 12,
      fallbackDepth: overrideFallbackDepth ?? card.personality.fallbackDepth,
      aggression: card.personality.aggression,
      pawnBias: card.personality.pawnPushBias,
      replyPort: reply.sendPort,
    ));

    final result = await reply.first as EngineSearchOutput;
    reply.close();
    _nativeAvailable = result.usedNativeLib;
    _nnueLoaded = result.usedNativeNnue;
    return result;
  }
}

const Map<Role, int> _pieceValues = {
  Role.pawn: 100,
  Role.knight: 320,
  Role.bishop: 330,
  Role.rook: 500,
  Role.queen: 900,
  Role.king: 0,
};

int _evalBoard(Position pos, double aggression, double pawnBias) {
  if (pos.isCheckmate) return pos.turn == Side.white ? -20000 : 20000;
  if (pos.isStalemate || pos.isInsufficientMaterial) return 0;

  int score = 0;
  for (final entry in pos.board.pieces) {
    final sq = entry.$1;
    final piece = entry.$2;
    final base = _pieceValues[piece.role] ?? 0;
    final rankIdx = sq.value >> 3;
    final fileIdx = sq.value & 7;
    final rank = piece.color == Side.white ? rankIdx : (7 - rankIdx);
    final fileDist = (fileIdx - 3.5).abs();

    int pst = 0;
    if (piece.role == Role.pawn) {
      pst = (rank * 12 * pawnBias).round() + ((3.5 - fileDist) * 6).round();
    } else if (piece.role == Role.knight || piece.role == Role.bishop) {
      pst = ((3.5 - fileDist) * 10 * aggression).round() + (rank * 5);
    } else if (piece.role == Role.queen) {
      pst = ((3.5 - fileDist) * 4).round();
    }

    final total = base + pst;
    score += (piece.color == Side.white) ? total : -total;
  }

  if (pos.isCheck) score += (pos.turn == Side.white) ? -35 : 35;
  return score;
}

int _negamax(
  Position pos,
  int depth,
  int alpha,
  int beta,
  double aggression,
  double pawnBias,
  List<int> nodeCounter,
) {
  nodeCounter[0]++;
  if (pos.isGameOver || depth <= 0) {
    final wScore = _evalBoard(pos, aggression, pawnBias);
    return pos.turn == Side.white ? wScore : -wScore;
  }

  final moves = <NormalMove>[];
  for (final entry in pos.legalMoves.entries) {
    final from = entry.key;
    for (final to in entry.value.squares) {
      final piece = pos.board.pieceAt(from);
      final toRank = to.value >> 3;
      final isPromo = piece?.role == Role.pawn && (toRank == 7 || toRank == 0);
      moves.add(NormalMove(from: from, to: to, promotion: isPromo ? Role.queen : null));
    }
  }
  if (moves.isEmpty) {
    final wScore = _evalBoard(pos, aggression, pawnBias);
    return pos.turn == Side.white ? wScore : -wScore;
  }

  moves.sort((a, b) {
    final capA = pos.board.pieceAt(a.to) != null ? 1 : 0;
    final capB = pos.board.pieceAt(b.to) != null ? 1 : 0;
    final proA = a.promotion != null ? 2 : 0;
    final proB = b.promotion != null ? 2 : 0;
    return (capB + proB).compareTo(capA + proA);
  });

  int best = -30000;
  for (final m in moves) {
    final next = pos.playUnchecked(m);
    final sc = -_negamax(next, depth - 1, -beta, -alpha, aggression, pawnBias, nodeCounter);
    if (sc > best) best = sc;
    if (best > alpha) alpha = best;
    if (alpha >= beta) break;
  }
  return best;
}

EngineSearchOutput _runDartFallbackSearch({
  required String fen,
  required int depth,
  required double aggression,
  required double pawnBias,
}) {
  final setup = Setup.parseFen(fen);
  final pos = Chess.fromSetup(setup);
  final rng = Random();
  final nodeCounter = [0];

  final moves = <NormalMove>[];
  for (final entry in pos.legalMoves.entries) {
    final from = entry.key;
    for (final to in entry.value.squares) {
      final piece = pos.board.pieceAt(from);
      final toRank = to.value >> 3;
      final isPromo = piece?.role == Role.pawn && (toRank == 7 || toRank == 0);
      moves.add(NormalMove(from: from, to: to, promotion: isPromo ? Role.queen : null));
    }
  }

  if (moves.isEmpty) {
    return const EngineSearchOutput(
      uciMove: '',
      evalCpWhite: 0,
      depth: 0,
      nodes: 0,
      pv: '',
      usedNativeNnue: false,
      usedNativeLib: false,
    );
  }

  moves.shuffle(rng);
  NormalMove bestMove = moves.first;
  int bestScore = -30000;

  for (final m in moves) {
    final next = pos.playUnchecked(m);
    final sc = -_negamax(
      next,
      max(1, depth - 1),
      -30000,
      30000,
      aggression,
      pawnBias,
      nodeCounter,
    );
    if (sc > bestScore) {
      bestScore = sc;
      bestMove = m;
    }
  }

  final whiteCp = pos.turn == Side.white ? bestScore : -bestScore;
  return EngineSearchOutput(
    uciMove: bestMove.uci,
    evalCpWhite: whiteCp,
    depth: depth,
    nodes: nodeCounter[0],
    pv: bestMove.uci,
    usedNativeNnue: false,
    usedNativeLib: false,
  );
}
