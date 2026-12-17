# lexborpp CSS Selector Benchmark

## 概要

`lexborpp` の CSS セレクタ検索において、3つの実装方式の処理時間を比較する。

| 方式 | 説明 |
|------|------|
| **NTTP** | `query_selector<"div#content">(root)` — コンパイル時にパース済み。専用マッチ関数がテンプレート再帰で生成される |
| **Runtime** | `query_selector(root, "div#content")` — 実行時にパース + spec 解釈 |
| **Naive** | `node_walker{root} \| tag<> \| id<>` + 手動ループ — lexborpp の range adapter を直接組み合わせる |

## テスト環境

- HTML サイズ: 942 bytes (ネスト付きセクション/記事/属性)
- 繰り返し回数: 10,000 回
- コンパイラ最適化: `-O3 -march=native` (`./build.sh` = `LEXBORPP_NATIVE_ARCH=ON` + Release)
- 計測日: 2026-12-17 (gcc 16.2.1 / x86_64 Linux)

## 実行方法

```bash
./build.sh          # LEXBORPP_NATIVE_ARCH=ON で configure & build
./build/bench_css_selector
```

## 結果: query_selector (最初の1件)

| セレクタ | NTTP (μs) | Runtime (μs) | Naive (μs) | Naive/NTTP |
|---------|-----------|-------------|-----------|------------|
| `#leaf-b` (via tree) | 0.045 | 0.361 | 0.107 | 2.4x |
| `article.card` | 0.020 | 0.203 | 0.014 | 0.7x |
| `section#tree > article.card` | 0.021 | 0.257 | 0.016 | 0.7x |
| `section#tree article.card p` | 0.044 | 0.315 | 0.019 | 0.4x |
| `article#a + article#b` (adj sibling) | 0.049 | 0.300 | 0.063 | 1.3x |
| `article#a ~ article` (follow sibling) | 0.045 | 0.265 | 0.048 | 1.1x |
| `div[data-role=main]` | 0.041 | 0.217 | 0.041 | 1.0x |
| `p.match` | 0.155 | 0.443 | 0.206 | 1.3x |
| `p, span > b` (group) | 0.025 | 0.270 | 0.014 | 0.5x |

## 結果: query_selector_all (全件)

| セレクタ | NTTP (μs) | Runtime (μs) | Naive (μs) | Naive/NTTP |
|---------|-----------|-------------|-----------|------------|
| `article.card` | 0.166 | 0.404 | 0.299 | 1.8x |
| `section#tree article.card p` | 0.145 | 0.542 | 0.201 | 1.4x |
| `p, span > b` (group) | 0.273 | 0.749 | 0.474 | 1.7x |

## 総評

### Naive が高速なケース

小さな DOM では Naive が NTTP より高速になるセレクタがあります。

- `article.card`: Naive 0.014μs vs NTTP 0.020μs (Naive 約 1.4x)
- `section#tree > article.card`: Naive 0.016μs vs NTTP 0.021μs (Naive 約 1.3x)
- `p, span > b`: Naive 0.014μs vs NTTP 0.025μs (Naive 約 1.8x)

理由: range adapter (`tag<>`, `id<>`) は内部ループが非常に軽量です。DOM が小さくセレクタが単純な場合は、NTTP のテンプレート展開より手書きループの方が軽くなります。

### NTTP が高速なケース

ID を含む探索や `query_selector_all` では NTTP が Naive を上回ります。

- `#leaf-b` (via tree): NTTP 0.045μs vs Naive 0.107μs (NTTP 2.4x)
- `article#a + article#b`: NTTP 0.049μs vs Naive 0.063μs (NTTP 1.3x)
- `article.card` (all): NTTP 0.166μs vs Naive 0.299μs (NTTP 1.8x)
- `p, span > b` (all): NTTP 0.273μs vs Naive 0.474μs (NTTP 1.7x)

理由: NTTP は右から左の再帰で効率的に探索範囲を絞り込みます。Naive は手動ループで複雑な結合子や複数マッチを実装する必要があり、コードが膨張しやすいです。

### Runtime は約 0.2〜0.75μs

Runtime 版は毎回パース + spec 解釈があるため固定コストがありますが、フラットな `selector_spec<32>` (約 3KB) をスタックに構築するだけで、1 クエリあたり約 0.20〜0.75μs です。

### 選択指針

| ニーズ | 推奨方式 |
|--------|---------|
| 静的セレクタ + 大規模 DOM | **NTTP** — パースゼロ、コンパイル時最適化 |
| 静的セレクタ + 小規模 DOM | **NTTP または Naive** — セレクタ次第で Naive が軽い場合がある |
| 動的セレクタ | **Runtime** — 他の選択肢なし |
| 保守性 + 一貫したパフォーマンス | **NTTP** — Naive はセレクタごとの手書きが必要 |
