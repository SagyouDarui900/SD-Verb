# SD-Verb

[日本語](README.md) | [English](README.en.md)

9 種類の残響アルゴリズム、テンポ同期対応ゲート、および 2 段階ダッキング機能を備えた 64-bit VST3 リバーブプラグインです。

- **フォーマット**: VST3 (64-bit)
- **対応 OS**: Windows 10 / Windows 11 (x64)
- **フレームワーク**: JUCE 8 (C++20)
- **バージョン**: 1.6.5
- **ライセンス**: MIT License（本体ソースコード）。JUCE 8 でビルドした VST3 バイナリには AGPLv3 の条件が適用されます（「ライセンス」を参照）

## 主な機能

- **9 種類の残響アルゴリズム**
  - `DENSE`: 高速ウォルシュ・アダマール変換（FWHT）を用いた 8 チャンネル FDN リバーブ。
  - `METAL`: チャンネルあたり 4 並列コムフィルタと 2 直列オールパスフィルタで構成された Schroeder 型リバーブ（44.1 kHz 基準で右チャンネルに +23 サンプルのオフセットを付与）。
  - `PLATE`: `DENSE` より短く密なディレイ長を持つ 8 チャンネル FDN。
  - `MOD`: `DENSE` の FDN に LFO でディレイ長を変調するモード（`Mod Depth`、`Mod Rate: 0.05〜10.0 Hz`）。
  - `SHIMMER`: 帰還経路にピッチシフター（`+12` / `+7` / `+19` 半音）を入れた 8 チャンネル FDN。
  - `SPRING`: 4 並列コムフィルタと 4 直列分散性オールパスフィルタに変調を加えたスプリング風リバーブ。
  - `CONV`: ゼロレイテンシの分割コンボリューション（内蔵 IR 3 種：`Room 0.8 s`、`Plate 1.2 s`、`Hall 2.0 s`、またはユーザー読み込みの WAV / AIFF / FLAC ファイル最大 `2.0 s`、リバース対応）。プロジェクト読み込み時に保存されたユーザー IR ファイルが存在しない場合、内蔵 Hall へフォールバックするとともに、欠落したファイル名を画面に表示します。
  - `CHAMBER`: 立ち上がりが密で残響が短めの 8 チャンネル FDN。
  - `ROOM`: 短いディレイ長で構成された小空間向け 8 チャンネル FDN。
- **帯域別 Decay・Diffusion・テイルモード・Early Reflections**
  - FDN 系アルゴリズム（`DENSE`, `PLATE`, `MOD`, `SHIMMER`, `CHAMBER`, `ROOM`）では、低域（`200 Hz` 以下）・中域・高域（`2 kHz` 以上）ごとの Decay 倍率（`0.25〜4.0 倍`）および行列の拡散度（`Diffusion: 0〜100 %`）を設定できます。
  - テイルモード（`NORMAL`, `SWELL`, `NONLIN`）は先読みを使用せずレイテンシ 0 サンプルでエンベロープ整形を行います。
  - `Early Reflections`（4 タップ `5 / 11 / 19 / 29 ms`、`ER Balance`・`ER Size` 調整可）および `L/R Delay`（右チャンネル Wet のみ `0〜40 ms` 遅延）を備えています。
- **入力 / Wet EQ とテンポ同期**
  - 入力段に 2 次バターワース HPF / LPF、Wet 経路に HPF / LPF とピーキング EQ（`-24〜+6 dB`、周波数 `100〜5000 Hz`、初期値 `500 Hz`）を備えています。
  - `Pre-Delay`（最大 `2000 ms` 同期対応）、`Gate Hold`、および `Decay`（`60 / BPM × 音価`、上限 `10.0 秒`）を DAW テンポまたは `Manual BPM`（`20〜300 BPM`）に同期できます。`Decay` の音価は `1/4`、`1/2`、`1 小節`、`2 小節`、`10 拍`、`4 小節` から選びます。既定の `10 拍` は従来の `60 / BPM × 10 秒` と同じ秒数です。
- **共通サイドチェインによるゲート・ダッキング・Freeze**
  - ゲート（`-3.0 dB` ヒステリシス、`OPEN / HOLD / SHUT` の 3 状態）とダッキング（`Threshold`、本則の dB 比である `Ratio`、`Release`、および `Single / 2-Stage` モード）を備えています。`Ratio 1.0` は減衰なしで、`2-Stage` は二段リリース（速く閉じ、4 倍遅く戻る）です。ダッキング中に幅を広げる処理はありません。
  - 検出信号は既定では原音（Dry）入力ですが、`Trigger Source` を `External` にすると外部サイドチェイン入力（VST3 の 3/4 チャンネル）から取ります。サイドチェインが 1 チャンネルの場合はそのチャンネルを L=R として検出します。サイドチェインが接続されていない場合、`External` は原音入力へフォールバックし、フォールバック中は画面のトリガー表示が `TRIG: EXT (INT)` になります。
  - `Freeze` はコアへの新規入力を停止し、内部の残響を `Decay 30 秒` 相当で保持します。`CONV` では `Freeze` はホストパラメータとして `0` に戻ります（IR のテールをコアで保持できないため）。
- **リアルタイム処理と出力保護**
  - ゼロレイテンシ（PDC 0 サンプル）、オーディオスレッドでの動的メモリ確保なし、`5.0 ms` のパラメータスムージング、および出力リミッター（シーリング `-0.2 dBFS`）を備えています。リミッターの検出はサンプルピークであり、トゥルーピークではありません。先読みは入れていないため、レイテンシは 0 サンプルのままです。
  - モノラル出力ではステレオで処理したあと `0.5 * (L + R)` を出力します。
  - ホストバイパス時は残響テールを約 `100 ms` かけてフェードアウトしてから内部状態をリセットします。フェード中にバイパスを解除すると、残っていたテールがそのまま続きます。バイパス時はエンベロープスコープの表示も消去されます。
  - アスペクト比固定リサイズ（基準 `800 × 524 px`、最小 `680 × 445 px`、最大 `1600 × 1048 px`）、Monitor Deck（残響エンベロープの概念図 `EFFECTIVE SHAPE` とライブ `DRY / WET / GR` メーター、ゲート状態ランプ、`LIM` 表示）、およびシグナルフロー帯（`FLOW`）を搭載しています。
- **表示とフォント**
  - 配色は Light / Orange 固定パレットで、テーマ切替はありません。
  - 組み込みフォントは表示用の Audiowide と数値用の Share Tech Mono です。
- **A/B 比較スロットと Mix ロック**
  - 2 つの A/B スロットに現在の全パラメータ状態を保存し、切り替えて比較できます。A/B の呼び戻しは変わったパラメータだけをプリセット適用と同じ経路でホストへ通知します（v1.6.2 で保存したスロットでは最大 54 個、v1.6.1 以前で保存したスロットではその版のパラメータ数分）。オートメーション再生中に A/B すると、次のオートメーション点が呼び戻した値を上書きします。
  - A/B スロットの内容と選択中のスロットはプロジェクト保存に含まれ、次回読み込み時に復元されます。A/B を含まない古い保存データは空のスロットとして読み込まれます。
  - Mix ロックはプリセット切替時に Mix 値だけを保持します。

## 用語説明

- **FDN (Feedback Delay Network)**: 複数の遅延線（ディレイライン）の出力を行列で混合し、入力側へ帰還させて残響を生成する方式です。
- **Schroeder 型リバーブ**: 並列コムフィルタと直列オールパスフィルタを組み合わせて残響を生成する方式です。
- **コンボリューションリバーブ**: 録音または生成したインパルスレスポンス（IR）と入力信号を畳み込むことで空間の残響を再現する方式です。
- **リバーブダッキング (Reverb Ducking)**: 原音（Dry 信号）の音量に応じて残響音（Wet 信号）のゲインを一時的に下げ、原音と残響音の重なりを抑える処理です。
- **ゲートリバーブ (Gated Reverb)**: 入力音が閾値を下回った後、設定した保持時間（Hold）だけ残響を維持し、その後指定したリリース時間で急激に遮断する処理です。
- **Diffusion（拡散度）**: FDN 帰還行列における各ディレイライン間の混合度合いです。値が大きいほど残響の密度が高まります。
- **FWHT (Fast Walsh-Hadamard Transform)**: 8 チャンネルの信号を互いに混合する直交行列演算を、乗算ではなく加減算のみで高速に行う計算手法です。
- **PDC (Plugin Delay Compensation)**: プラグイン内部の処理遅延を DAW へ通知して他トラックと再生位置を揃える機能です。本プラグインは遅延が 0 サンプルです。
- **ヒステリシス**: ゲートが開く閾値と閉じる閾値に差（本プラグインでは `-3.0 dB`）を設け、境界付近での頻繁な開閉を防ぐ仕組みです。
- **サンプルピーク / トゥルーピーク**: サンプルピークは離散サンプル値そのものの最大絶対値、トゥルーピークはオーバーサンプリングで補間した連続波形の最大値です。
- **dB 比（ダッカーの Ratio）**: 閾値を超えた dB 量に対し `超過 dB × (1 - 1 / Ratio)` だけ減衰させる計算です。例えば超過が `+6 dB`・`Ratio 2.0` なら `-3 dB` 下げます。
- **等パワーフェード / 無相関**: 等パワーフェードは `cos` / `sin` のカーブを使い、互いに相関がない（波形が一致しない）2 信号を混合する際の中間点での音量低下を防ぎます。

## 操作方法

1. `1. SPACE CORE` 列上部のアルゴリズム選択メニューで 9 種類のモードから残響方式を選びます。モード固有のパラメータ（`MOD`、`SHIMMER`、`CONV`）は選択時にのみ表示されます。
2. `Size`、`Decay`、`Damping`、`Pre-Delay` で空間の基本特性を調整します。
3. 必要に応じて下部の `4. WET EQ, EARLY REFLECTIONS & SYNC` セクションで Wet EQ、初期反射、L/R Delay、Mix Law、またはテンポ同期を設定します。
4. `FLOW` 帯の各ブロックをクリックすると、対応するセクションヘッダーが一時的に強調表示されます。

### 画面操作

| 操作 | 動作 |
| :--- | :--- |
| ドラッグ・マウスホイール | パラメータ値の変更 |
| `Shift` + ドラッグ | 微調整（全範囲の操作に必要なドラッグ距離が 10 倍になる） |
| ダブルクリック | ノブを初期値へ戻す |
| `Alt` + クリック / `Shift` + ダブルクリック / 数値欄クリック | キーボードによる数値直接入力（`12k`、`1/16T` 等の表記に対応） |
| 右クリック（ノブ） | DAW ホストのパラメータメニュー表示 |
| `A` / `B` ボタン | A/B スロットの切り替え。状態の保存と呼び出しを行い、呼び出し時に各パラメータをホストへ通知する |
| `MIX LOCK` ボタン | プリセット切替時に Mix 値を固定する |
| ウィンドウ右下隅のドラッグ | アスペクト比（`800:524`）を保持したリサイズ |

## パラメータ一覧

すべてのパラメータ（全 54 個）は DAW のオートメーションおよびプロジェクト保存に対応しています。

| パラメータ ID | 表示名 | 範囲 / 選択肢 | 初期値 | 説明 |
| :--- | :--- | :--- | :--- | :--- |
| `algo` | Mode | `DENSE`, `METAL`, `PLATE`, `MOD`, `SHIMMER`, `SPRING`, `CONV`, `CHAMBER`, `ROOM` | `DENSE` | 残響アルゴリズムの選択。FDN 系同士（`DENSE` / `PLATE` / `MOD` / `SHIMMER` / `CHAMBER` / `ROOM`）の切替ではテールを維持し、ディレイ長を数 ms かけて連続的に変化させる。この遅延時間の追従処理はアルゴ切替時だけでなく `Size` / `Decay` の操作時にも掛かり、読み出し位置が約 3 ms 遅れて追従する。トポロジが変わる切替（FDN ↔ Schroeder ↔ `CONV`）ではウェットを約 `8 ms` の等パワーフェードで落としてから切り替え、ドライは途切れない |
| `size` | Size | `10.0 〜 100.0 %` | `35.0 %` | 空間サイズ倍率（`CONV` では IR 使用長 `10〜100%`） |
| `decay` | Decay | `0.05 〜 10.00 s` | `0.80 s` | 残響の減衰時間（RT60）。`CONV` では IR に `10^(-3t/Decay)` のエンベロープとして掛かり、IR 自身の減衰と掛け合わされて短い方がテイル長を決める |
| `pdly_sync` | Pre-Delay Sync | `Off` / `On` | `Off` | Pre-Delay の ms / テンポ同期切替 |
| `predelay` | Pre-Delay | `0.0 〜 100.0 ms` | `10.0 ms` | 同期オフ時のプリディレイ時間 |
| `pdly_rate` | Pre-Delay Rate | `1/64` 〜 `1/4D` | `1/32` | 同期オン時のプリディレイ音価（上限 `2000 ms`） |
| `damping` | Damping | `0.0 〜 100.0 %` | `40.0 %` | 帰還ループ内の高域減衰量 |
| `in_hpf` | Low Cut | `20 〜 1000 Hz` | `120 Hz` | 入力段 2 次バターワース HPF |
| `in_lpf` | High Cut | `1000 〜 20000 Hz` | `12000 Hz` | 入力段 2 次バターワース LPF |
| `gate_enabled` | Gate Active | `Off` / `On` | `Off` | ゲートの有効化 |
| `gate_thresh` | Gate Thresh | `-60.0 〜 0.0 dB` | `-24.0 dB` | ゲートが開く閾値 |
| `gate_sync` | Hold Sync | `Off` / `On` | `Off` | ゲート保持時間の ms / テンポ同期切替 |
| `gate_hold` | Hold Time | `0.0 〜 500.0 ms` | `80.0 ms` | 同期オフ時のゲート保持時間 |
| `gate_rate` | Hold Rate | `1/32` 〜 `1/8D` | `1/16` | 同期オン時のゲート保持音価 |
| `gate_rel` | Gate Rel | `5.0 〜 300.0 ms` | `30.0 ms` | ゲートが閉じるまでの減衰時間 |
| `duck_amount` | Ducking | `0.0 〜 100.0 %` | `0.0 %` | 原音入力時の残響減衰量 |
| `lofi_enabled` | Lo-Fi Feedback | `Off` / `On` | `Off` | 帰還ループ内のサンプルレート低減とビット量子化 |
| `width` | Width | `0.0 〜 200.0 %` | `100.0 %` | 残響音の Mid/Side ステレオ幅 |
| `mix` | Mix | `0.0 〜 100.0 %` | `30.0 %` | 原音と残響音の混合比率（混合則は `mix_law`） |
| `mod_depth` | Mod Depth | `0.0 〜 100.0 %` | `0.0 %` | `MOD` モード専用の変調深さ |
| `shim_amount` | Shimmer Amount | `0.0 〜 100.0 %` | `0.0 %` | `SHIMMER` モード専用のピッチシフト帰還量（`100 %` は現在の `Size` / `Decay` で許される上限。安定化のため上限を超える実効ゲインにはならない） |
| `shim_interval` | Shimmer Interval | `+12` / `+7` / `+19` | `+12` | `SHIMMER` モード専用のシフト音程（半音） |
| `ir_select` | Impulse Response | `Room`, `Plate`, `Hall`, `User File` | `Hall` | `CONV` モード専用の IR 選択 |
| `ir_reverse` | IR Reverse | `Off` / `On` | `Off` | `CONV` モード専用の IR 反転 |
| `bpm_manual` | Manual BPM | `20.0 〜 300.0 BPM` | `120.0 BPM` | 手動設定またはホスト BPM 未取得時に使用するテンポ |
| `bpm_host` | Use Host BPM | `Off` / `On` | `On` | DAW のホスト BPM 使用の有効化 |
| `decay_sync` | Decay Sync | `Off` / `On` | `Off` | Decay のテンポ同期（`60 / BPM × 音価`、上限 `10.0 s`。音価は `decay_rate`） |
| `wet_hpf` | Wet Low Cut | `20 〜 1000 Hz` | `20 Hz` | Wet 信号専用のハイパスフィルタ |
| `wet_lpf` | Wet High Cut | `1000 〜 20000 Hz` | `20000 Hz` | Wet 信号専用のローパスフィルタ |
| `wet_mid` | Wet Mid | `-24.0 〜 +6.0 dB` | `0.0 dB` | Wet 信号専用のピーキング EQ（周波数は `wet_mid_freq`） |
| `wet_mid_freq` | Wet Mid Freq | `100 〜 5000 Hz` | `500 Hz` | Wet Mid ピーキング EQ の周波数（従来の固定 `500 Hz` が初期値） |
| `er_amount` | Early Refl | `0.0 〜 100.0 %` | `0.0 %` | 初期反射（4 タップ）の混合量 |
| `freeze` | Freeze | `Off` / `On` | `Off` | コア内の残響テールを保持。`CONV` では `0` に戻る（ホストパラメータとして） |
| `duck_mode` | Duck Mode | `Single` / `2-Stage` | `Single` | ダッキングの段数。`2-Stage` は二段リリース（速く閉じ、4 倍遅く戻る）。幅を広げる処理ではない |
| `lr_delay` | L/R Delay | `0.0 〜 40.0 ms` | `0.0 ms` | 右チャンネル Wet 信号の遅延時間 |
| `duck_thresh` | Duck Thresh | `-60.0 〜 0.0 dB` | `-36.0 dB` | ダッカーの動作閾値 |
| `duck_ratio` | Duck Ratio | `1.0 〜 10.0` | `1.0` | ダッカーのレシオ（本則の dB 比。しきい値超過 dB × `(1 - 1 / Ratio)` だけ下げる。`1.0` は減衰なし） |
| `duck_release` | Duck Release | `10.0 〜 500.0 ms` | `80.0 ms` | ダッカーのリリース時間（`2-Stage` の二段目は 4 倍遅く戻る） |
| `out_gain` | Out Gain | `-24.0 〜 +12.0 dB` | `0.0 dB` | Mix 後の最終出力ゲイン |
| `out_limit` | Out Limiter | `Off` / `On` | `On` | `-0.2 dBFS` シーリングのソフトリミッター（サンプルピーク検出であり、トゥルーピークではない。先読みなし、レイテンシ 0 サンプル） |
| `er_balance` | ER Balance | `0.0 〜 100.0 %` | `50.0 %` | Early / Late バランス |
| `er_size` | ER Size | `0.5 〜 2.0` | `1.0` | 初期反射タップの遅延時間倍率 |
| `decay_low` | Low Decay | `0.25 〜 4.0` | `1.0` | 低域（`200 Hz` 以下）の Decay 倍率（FDN 系のみ） |
| `decay_mid` | Mid Decay | `0.25 〜 4.0` | `1.0` | 中域の Decay 倍率（FDN 系のみ） |
| `decay_high` | High Decay | `0.25 〜 4.0` | `1.0` | 高域（`2 kHz` 以上）の Decay 倍率（FDN 系のみ） |
| `mod_rate` | Mod Rate | `0.05 〜 10.0 Hz` | `0.3 Hz` | `MOD` モード専用の LFO 速度 |
| `diffusion` | Diffusion | `0.0 〜 100.0 %` | `100.0 %` | FDN 行列の拡散度（FDN 系のみ） |
| `tail_mode` | Tail Mode | `NORMAL`, `SWELL`, `NONLIN` | `NORMAL` | Wet テイルのエンベロープ整形モード（`SWELL` は原音中は抑え、切れてから持ち上がる。時間反転はしない） |
| `trig_source` | Trigger Source | `Internal`, `External` | `Internal` | ゲート／ダッカーの検出信号（`External` はサイドチェイン入力 3/4 チャンネル、1 チャンネルの場合はそのチャンネルを L=R として検出、未接続時は原音入力へフォールバックし、画面に `TRIG: EXT (INT)` と表示する） |
| `nonlin_hold_ms` | Nonlin Hold | `50 〜 2000 ms` | `320 ms` | `NONLIN` テイルモードの保持時間（`Decay` とは連動しない）。エディタのノブは FDN 系モードで `NONLIN` のときだけ表示される（`CONV` ではホスト／オートメーションからのみ編集できる） |
| `er_source` | ER Source | `Dry`, `Filtered` | `Dry` | 初期反射の取り出し点（`Filtered` は入力 Low/High Cut を通した原音。プリディレイは通らない） |
| `lofi_steps` | Lo-Fi Steps | `256 〜 1024` | `384` | Lo-Fi 量子化の段数（`384` は従来の固定値、約 8.6 bit） |
| `decay_rate` | Decay Rate | `1/4`、`1/2`、`1 Bar`、`2 Bars`、`10 Beats`、`4 Bars` | `10 Beats` | `Decay Sync` オン時の Decay の音価（`60 / BPM × 拍数`、上限 `10.0 s`）。既定の `10 Beats` は従来の `60 / BPM × 10 秒` と同じ秒数。`4 Bars` は 16 拍（120 BPM で 8 秒）。エディタの下部ストリップの `D-SYNC` ボタンの隣のコンボで選べる |
| `mix_law` | Mix Law | `Linear` / `Equal Power` | `Linear` | Mix の混合則。`Linear` は従来の `(1-m) * Dry + m * Wet`。`Equal Power` は `cos` / `sin` で、無相関の Wet が 50% で 3 dB 下がる音量低下をなくす。下部ストリップ右端の `LAW: LINEAR` / `LAW: EQ PWR` ボタンで切り替えられる。バイパスフェード中のテイルも同じ混合則で鳴る |

## プリセット一覧

| # | プリセット名 | モード | 設定概要 |
| :---: | :--- | :---: | :--- |
| 0 | `Default (Init)` | `DENSE` | 初期設定（`Decay 0.80 s`, `Mix 30%`） |
| 1 | `Main Lead - Tight Ducking` | `DENSE` | `Ducking 55%`, `Low Cut 220 Hz` による主旋律向け設定 |
| 2 | `Main Lead - 1/16 Gate` | `DENSE` | 16 分音符間隔で残響を区切る同期ゲート設定 |
| 3 | `Harmony / Backing - Wide` | `DENSE` | `Width 165%`, `300 Hz〜8.5 kHz` 帯域制限のハモリ向け設定 |
| 4 | `Vocal - Short Room + Duck` | `DENSE` | `Pre-Delay 20 ms`, `Ducking 45%` のボーカル向け設定 |
| 5 | `Drum Snare - Gated Metal` | `METAL` | `Hold 120 ms` / `Release 35 ms` のゲートリバーブ設定 |
| 6 | `Drum Kit - Tight Room` | `DENSE` | `Size 22%`, `Decay 0.38 s` の短い空間設定 |
| 7 | `SE / Synth Hit - Metallic Tail` | `METAL` | `Size 78%`, `Decay 2.40 s` の金属的残響設定 |
| 8 | `Main Lead - 1/16 Sync Pre-Delay` | `DENSE` | 16 分音符同期 Pre-Delay と `Ducking 40%` の設定 |
| 9 | `SE / Retro - Lo-Fi Metal` | `METAL` | `Lo-Fi Feedback` と `1/16T` 同期ゲートの設定 |
| 10 | `Vocal - Bright Plate` | `PLATE` | `Pre-Delay 15 ms`, `Ducking 30%` のプレートリバーブ設定 |
| 11 | `Pad - Modulated Hall` | `MOD` | `Mod Depth 60%`, `Decay 2.80 s` のホール設定 |
| 12 | `Pad - Shimmer +12` | `SHIMMER` | `+12 st` シマー（`70%`）と `Decay 2.20 s` の設定 |
| 13 | `SE / Retro - Spring` | `SPRING` | `Lo-Fi Feedback` 付きのスプリングリバーブ設定 |
| 14 | `Hall - Convolution` | `CONV` | 内蔵 Hall IR（`2.0 s`）と `Pre-Delay 15 ms` の設定 |
| 15 | `Vocal - BPM Sync + Wet EQ` | `DENSE` | 140 BPM 同期 Decay、Wet 500 Hz `-6 dB`、初期反射 `25%`、2 段階ダッキング |
| 16 | `Pad - Wide Early Tail` | `DENSE` | 初期反射 `40%` と `L/R Delay 20 ms` の設定 |
| 17 | `Room - Vocal Booth` | `ROOM` | 小空間ブース（`Size 18%`, `Decay 0.28 s`）、`ER Source: Filtered`、帯域別 Decay 設定 |
| 18 | `Room - Wood Studio` | `ROOM` | 中規模スタジオ（`Size 32%`, `Decay 0.55 s`）、低域寄り Decay、`Diffusion 85%`、`Equal Power` |
| 19 | `Room - Dialogue Tight` | `ROOM` | セリフ向け短残響（`Decay 0.22 s`, `Mix 16%`）、ダッキング `Ratio 2.5`、`ER Source: Filtered` |
| 20 | `Room - Drum Overhead Air` | `ROOM` | ドラムオーバーヘッド向けステレオ空間（`Width 135%`, 高域 Decay `1.1x`） |
| 21 | `Chamber - Classic Vocal` | `CHAMBER` | ボーカル向けチェンバー（`Decay 1.35 s`）、2 段階ダッキング（`Ratio 3.5`）、`Equal Power` |
| 22 | `Chamber - Dark Vintage` | `CHAMBER` | 高域を抑えた暗めのチェンバー（`Wet High Cut 6.5 kHz`, 低域 Decay `1.35x`） |
| 23 | `Chamber - Strings Lush` | `CHAMBER` | ストリングス向けの広いチェンバー（`Size 66%`, `Width 145%`, `L/R Delay 6 ms`） |
| 24 | `Chamber - Snare Depth` | `CHAMBER` | スネアに奥行きを足す設定（`Decay 0.95 s`, 低域 `0.55x`, 高域 `1.2x`, `ER 40%`） |
| 25 | `Plate - Warm Vocal` | `PLATE` | ボーカル向けプレート（`Pre-Delay 28 ms`, ダッキング `Ratio 3.0`, Wet Mid `420 Hz -4 dB`） |
| 26 | `Plate - Gold Drum` | `PLATE` | スネア・タム向けの明るいプレート（`Decay 0.85 s`, 高域 Decay `1.35x`, `Diffusion 95%`） |
| 27 | `Plate - Dark 140` | `PLATE` | 高域を抑えたクラシックプレート（`Damping 70%`, `Wet High Cut 7 kHz`） |
| 28 | `Plate - Slap Echo Sparse` | `PLATE` | 低拡散度（`Diffusion 22%`）と `Pre-Delay 45 ms` による疎なプレートエコー |
| 29 | `Hall - Concert Balanced` | `DENSE` | ホール残響（`Size 82%`, `Decay 2.80 s`）、低域 `1.3x` / 高域 `0.6x`、`ER Size 1.4x` |
| 30 | `Hall - Cathedral Huge` | `DENSE` | 大空間ロングホール（`Size 98%`, `Decay 6.80 s`, `ER Size 1.8x`, `Mix 45%`） |
| 31 | `Lead - 1 Bar Sync Duck` | `DENSE` | `1/16` Pre-Delay と `1 Bar` Decay 同期、2 段階ダッキング（`Ratio 4.5`） |
| 32 | `Lead - Ext SC Ducker` | `DENSE` | 外部サイドチェイン（`Trigger Source: External`）駆動の 2 段階ダッキング（`Ratio 6.0`） |
| 33 | `Pad - Sparse Grainy Tail` | `DENSE` | 低拡散度（`Diffusion 15%`）と `L/R Delay 18 ms` の粒立ちがあるパッド残響 |
| 34 | `Pad - Swell Bloom` | `DENSE` | `Tail Mode: SWELL` により原音後に持ち上がるパッド残響（`Decay 3.80 s`） |
| 35 | `Guitar - Swell Ambient` | `MOD` | `Tail Mode: SWELL` と緩やかな変調（`Mod Rate 0.65 Hz`）のアンビエントギター設定 |
| 36 | `Snare - 80s Nonlin Gated` | `PLATE` | `Tail Mode: NONLIN`（`Nonlin Hold 280 ms`）による 80 年代風ゲートスネア |
| 37 | `Drum - Nonlin Short Slam` | `ROOM` | `Tail Mode: NONLIN`（`Nonlin Hold 140 ms`）と初期反射 `55%` の短いゲートドラム |
| 38 | `Mod - Chorus Lush` | `MOD` | `Mod Rate 2.2 Hz`, `Mod Depth 65%` によるコーラス感のある短残響 |
| 39 | `Mod - Tape Warble` | `MOD` | 遅い変調（`0.45 Hz`, `85%`）と `Lo-Fi`（`512 steps`）を組み合わせたテープ風設定 |
| 40 | `Mod - Vibrato Dream` | `MOD` | 速い変調（`5.2 Hz`, `75%`）と `Width 170%` の浮遊感ある空間設定 |
| 41 | `Shimmer - Fifth +7 Warm` | `SHIMMER` | `+7 st`（5 度）シマー（`62%`）と `Wet High Cut 9 kHz` の丸い響き |
| 42 | `Shimmer - Airy +19` | `SHIMMER` | `+19 st`（1 オクターブ+5 度）シマー（`50%`）の高域向け残響 |
| 43 | `Shimmer - Swell Pad` | `SHIMMER` | `+12 st` シマー（`78%`）と `Tail Mode: SWELL` のパッド設定（`Decay 5.50 s`） |
| 44 | `Spring - Surf Clean` | `SPRING` | `Lo-Fi` オフ、Wet Mid `1.6 kHz +3 dB` のクリーンなスプリング残響 |
| 45 | `Metal - Crushed Bit Gate` | `METAL` | `Lo-Fi`（`256 steps`）と `1/16` 同期ゲートを組み合わせた粗い金属残響 |
| 46 | `Conv - Plate Crisp` | `CONV` | 内蔵 Plate IR（`Size 85%`, `Decay 1.60 s`）と `Pre-Delay 14 ms` |
| 47 | `Conv - Reverse Hall FX` | `CONV` | 内蔵 Hall IR の反転再生（`IR Reverse: On`, `Mix 50%`） |

## インストールとビルド

### インストール

#### インストーラー版（自動配置・アンインストール対応）

1. GitHub の Releases ページから `SD-Verb-<バージョン>-win64-setup.exe` を取得し、実行します。`SD-Verb.vst3` は次のディレクトリに配置されます。
   ```text
   C:\Program Files\Common Files\VST3\SD-Audio\SD-Verb.vst3
   ```
   Windows SmartScreen の警告が表示された場合は、「詳細情報」を選択してから「実行」を選択します。
2. DAW を起動し、VST3 プラグインの再スキャンを実行します。

#### ZIP 版（手動配置）

1. GitHub の Releases ページから `SD-Verb-Windows-x64.zip` を取得し、展開します。
2. `SD-Verb.vst3` フォルダを次のディレクトリに配置します。`SD-Audio` サブフォルダ内への配置も可能です。
   ```text
   C:\Program Files\Common Files\VST3\SD-Verb.vst3
   ```
3. DAW を起動し、VST3 プラグインの再スキャンを実行します。

### ビルド手順（Windows x64）

必要環境: Windows 10 / 11 (x64)、CMake 3.22 以上、Visual Studio 2022（C++ デスクトップ開発ワークロード）

```powershell
# 1. リポジトリ直下に JUCE 8 を配置（未配置の場合）
git clone --depth 1 --branch 8.0.9 https://github.com/juce-framework/JUCE.git JUCE

# 2. CMake 構成
cmake -S . -B build -G "Visual Studio 17 2022" -A x64

# 3. Release ビルド
cmake --build build --config Release -- /nr:false /m:1
```

ビルド成果物は `build/SDVerb_artefacts/Release/VST3/SD-Verb.vst3` に出力されます。

### テスト

```powershell
ctest --test-dir build -C Release --output-on-failure
```

- `FdnReverbTest`, `GateDuckerTest`, `ErBalReproTest`, `ProcessorTest`, `V130FeaturesTest`, `V131PerfTest`, `V132FixesTest`, `V140Light4Test`, `V150FeaturesTest`, `V160AuditFixesTest`, `V162FeaturesTest`

## 仕様上の補足

### ディレクトリ構成

```text
SD-Verb/
├── .github/
│   └── workflows/
│       └── build.yml
├── CMakeLists.txt
├── LICENSE                  # 本体ソースコード (MIT)
├── LICENSE-AGPLv3.txt       # JUCE 8 でビルドしたバイナリに適用される AGPLv3 の全文
├── README.md
├── README.en.md
├── Resources/
│   └── Fonts/               # Audiowide, Share Tech Mono (SIL OFL 1.1)
├── Source/
│   ├── PluginEditor.*       # GUI エディタ
│   ├── PluginProcessor.*    # オーディオプロセッサ・APVTS
│   ├── StrictParse.h        # ロケール非依存の厳密な数値パース
│   ├── dsp/
│   │   ├── FactoryPresets.h
│   │   ├── FdnReverb.h
│   │   ├── GateDucker.h
│   │   ├── RateTables.h
│   │   └── Sanitize.h
│   └── ui/
│       ├── RetroLookAndFeel.h
│       ├── SDCommonUI.h
│       └── VerbVisualizer.h
└── Tests/                   # 単体・統合テスト群
```

## 注意事項

- v1.6.0 でメーカーコードを `Sdau` から `SgDr` へ統一したため、VST3 の UID が変わります。既存のプロジェクトでは旧バージョンとして認識されず、プラグインの再挿入が必要です。プラグインコード `Sdvb` と Vendor `SD-Audio` は変わりません。
- v1.6.2 で `NONLIN` テイルモードの保持時間が `Decay` の 40% から `Nonlin Hold`（既定 `320 ms`）の固定値に変わりました。`Decay` が `0.8 s` 以外の既存プロジェクトでは `NONLIN` の音が変わります。ファクトリプリセットはすべて `NORMAL` のため影響を受けません。
- v1.6.2 でアルゴリズム切替の挙動が変わりました。FDN 系同士の切替ではテールが維持されるようになり、トポロジが変わる切替ではウェットの短いフェードが入ります。切替直後のウェットの音量変化は以前より小さくなります。
- v1.6.2 で `CONV` の `Freeze` は `0` に戻るようになりました。`CONV` で `Freeze` をオンにしていた既存プロジェクトでは、読み込み後に `Freeze` がオフになります。
- v1.6.2 でモノラル出力に対応しました。ステレオで処理したあと `0.5 * (L + R)` を出力します。モノラル出力の既存プロジェクトでは、以前はリバーブが掛からず原音だけが出ていましたが、リバーブが掛かるようになります。
- v1.6.2 でダッカーの `Ratio` が本則の dB 比になりました。しきい値超過 dB × `(1 - 1 / Ratio)` だけ下げるため、`Ratio 1.0` は減衰なしです。従来は `Ratio 1.0` でもダッキングが掛かっていたため、ダッキングを使っていた既存プロジェクト（ファクトリプリセットでは `Main Lead - Tight Ducking`、`Main Lead - 1/16 Gate`、`Harmony / Backing - Wide`、`Vocal - Short Room + Duck`、`Drum Kit - Tight Room`、`Main Lead - 1/16 Sync Pre-Delay`、`Vocal - Bright Plate`、`Vocal - BPM Sync + Wet EQ` の 8 件）では、同じ量だけダッキングを掛けるには `Ratio` を上げる必要があります。
- v1.6.2 でダッキングの `2-Stage` が二段リリース（速く閉じ、4 倍遅く戻る）になりました。従来のダッキング中の幅広げはなくなり、`Width` ノブと二重にならなくなりました。
- v1.6.2 で `Decay Sync` が音価同期になりました。既定の音価は `10 Beats` で、従来の `60 / BPM × 10 秒` と同じ秒数のため、既存プロジェクトの `Decay` の秒数は変わりません。`4 Bars` は 16 拍（120 BPM で 8 秒）です。
- v1.6.2 で A/B の呼び戻しがホストへ通知するようになりました。オートメーション再生中に A/B すると、次のオートメーション点が呼び戻した値を上書きします。
- 外部サイドチェインは既定で無効（`Trigger Source` の既定は `Internal`）のため、既存のプロジェクトの挙動は変わりません。
- 本プラグインは生成 AI のサポートを受けて作成されました。個別の環境依存の不具合や機能追加要望には対応できない場合があります。不具合修正等のプルリクエストは受け付けています。
- 本ソフトウェアの使用によって生じた損害や障害について、作成者は責任を負いません。

## ライセンス

- **本体ソースコード**: [MIT License](LICENSE)（Copyright (c) 2026 🈂️行）
- **組み込みフォント** (`Audiowide`, `Share Tech Mono`): SIL Open Font License 1.1（`Resources/Fonts/Audiowide-OFL.txt`, `Resources/Fonts/ShareTechMono-OFL.txt`）
- **JUCE 8 でビルドした VST3 バイナリ**: [GNU Affero General Public License v3.0](LICENSE-AGPLv3.txt) の条件が適用されます。JUCE 8 は AGPLv3 / 商用ライセンスの二択で、本プラグインは AGPLv3 のまま配布します。JUCE のライセンス条項は [JUCE ライセンス条項](https://juce.com/juce-8-licence/) も参照してください。
- なお、ここでのライセンス表記はライセンス条件の要約であり、法的助言ではありません。ライセンスの判断が必要な場合は専門家に確認してください。
