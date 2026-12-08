# SD-Verb

[English](README.md) | [日本語](README.ja.md)

SD-Verb は、C++20 と JUCE 8 で実装された 64bit VST3 のリバーブプラグインです。Feedback Delay Network (FDN)、Schroeder 型、プレート、モジュレーション、シマー、スプリング、コンボリューションの 7 種類のリバーブアルゴリズムに加え、テンポ同期対応ゲートとダッキング機能を内蔵しています。

## 主な機能

- **7種類の残響アルゴリズム**
  - **DENSE**: 高速ウォルシュ・アダマール変換（FWHT）を用いた 8 チャンネル FDN リバーブ。
  - **METAL**: チャンネルあたり 4 並列コムフィルタと 2 直列オールパスフィルタで構成された Schroeder 型リバーブ（44.1 kHz 基準で R チャンネルに +23 サンプルのオフセットを付与）。
  - **PLATE**: DENSE より短く密なディレイ長を持つ 8 チャンネル FDN（立ち上がりが速く明るい残響）。
  - **MOD**: DENSE の FDN に 0.3 Hz の LFO でディレイ長を変調したもの（深さは Mod Depth で調整）。
  - **SHIMMER**: 帰還経路にピッチシフターを入れた DENSE の FDN（音程は +12 / +7 / +19 半音、量は Shimmer Amount で調整）。
  - **SPRING**: チャンネルあたり 4 並列コムフィルタと 4 直列の分散性オールパスフィルタで構成され、ディレイ長をゆっくり変調したスプリング風の残響。
  - **CONV**: ゼロレイテンシの分割コンボリューション（JUCE `juce::dsp::Convolution`）。内蔵の生成 IR（Room 0.8 s、Plate 1.2 s、Hall 2.0 s）またはユーザーが読み込んだ WAV / AIFF / FLAC ファイルを使用。
- **入力フィルタと Pre-Delay**
  - 線形補間付きの Pre-Delay（`0.0 - 100.0 ms`）。
  - 2次バターワース HPF（`20 - 1000 Hz`、Q = 0.7071）および LPF（`1000 - 20000 Hz`、Q = 0.7071）。
## v1.3.0: Wet & Sync

- **BPM同期（拡張）**: Pre-Delay の音価に `1/4`、`1/2`、`1/8D`、`1/4D` を追加（既存の音価は変わりません）。**Manual BPM**（`20 - 300 BPM`）は **Use Host BPM** が OFF のとき、または DAW から BPM が取得できないときに使われます。**Decay Sync** は Decay をテンポに合わせます。`60 / BPM × 10 秒`（例：`140 BPM → 4.29 秒`）で、上限 `5.0 秒` により遅いテンポでは半分になります（`60 BPM` なら `10 秒` のところ `5.0 秒`）。
- **Wet EQ**: Wet 信号だけに効く HPF（`20 - 1000 Hz`）、LPF（`1000 - 20000 Hz`）、`500 Hz` のピーキングカット／ブースト（`-24 - +6 dB`）。Dry 信号には色が付きません。`500 Hz` のカットは、リバーブの残響から低域・中域を切るという Wiki の指針に沿っています。
- **Early Reflections**: 固定の4タップ（`5 / 11 / 19 / 29 ms`）を Wet 信号に混ぜます（`0 - 100 %`）。`0 %` は完全なバイパスです。
- **Freeze**: すでに残響コアに入っているテールを、コアへの入力を止めて帰還を `30 秒` の Decay に保持することで維持します。コードやフレーズを鳴らしてからオンにしてください。空のコアでオンにすると無音になります。`CONV` には適用されません（IR のテールはコアで保持できません）。
- **2段階ダッキング**: 既存の1段階ダッカーに加え、ダッキング中はさらにテールを広げ、もう一段浅いダッキングを重ねます。
- **L/R Delay**: 右チャンネルの Wet 信号だけを `0 - 40 ms` 遅らせます（ステレオのずれ／ダブリングには約 `20 ms` が Wiki の指針です）。`0 ms` はバイパスです。Width の後に適用されるため、Dry 信号は遅れません。

## v1.3.1: 性能向上

新機能はなく、音も変わりません。以下の各項目は出力に影響しない処理だけを止めるもので、v1.3.0 の出力とのフィンガープリント比較で確認しています（1% 以内で一致。MOD はサインルックアップテーブルにより相対誤差約 1.4e-6）。

- **テール無音時の高速パス（FDN / METAL / SPRING）**: 入力が無音で、出力が最長ディレイラインより長い間 `-100 dBFS` 未満のままのとき、コアの処理を止めて無音を出力します。無音のあとに大きな入力が来たらコアは即座に再開するため、トランジェントが失われることはありません。無音区間は約 85% 高速化。
- **Wet EQ / Early Reflections のバイパス**: Wet EQ が既定値、Early Reflections が `0 %` のときは処理自体を止めます（Wet EQ 既定値で約 86% 高速化、Early Reflections `0 %` で約 50% 高速化）。
- **ゲート＆ダッカーの高速パス**: ゲート OFF かつ Duck `0` のときはゲイン処理を止めますが、エンベロープの追従は続けるため、あとから Duck を有効にしたときの反応は従来どおりです（アイドル時 約 68% 高速化）。
- **MOD / SHIMMER**: Mod Depth が `0` のときは変調を止めます。SHIMMER は実効ゲインが `-60 dB` 未満のときピッチシフターを止めます（MOD 約 22% 高速化）。
- **CONV**: ユーザー IR ファイルを `2.0 秒` までに切り詰めます（従来は `5.0 秒`）。内蔵 IR はサンプルレートごとにキャッシュし、選択されていない IR は生成しません。
- **Freeze**: フリーズ中のテールが `0.5 秒` の間 `-90 dBFS` 未満になったら帰還の計算を止めます（Freeze をオフにすると再開します）。
- **デノーマル対策**: オーディオスレッドは JUCE の `ScopedNoDenormals`（ハードウェアの FTZ / DAZ）下で動作します。ディレイラインとフィルタの状態は、高速パスへの初回移行時に一度だけゼロクリアします（サンプルごとのフラッシュは 10-25% 遅いと計測されたため採用しません）。
- **係数のキャッシュ**: 帰還ゲイン、ダンピング係数、フィルタ係数はパラメータが変わったときだけ再計算します。MOD / SPRING の LFO と SHIMMER のクロスフェードは 2048 エントリのサインルックアップテーブルを使います。

Linux での計測（5 秒 @ 48 kHz、5 回の最速値）: DENSE `-15 %`、MOD `-22 %`、SPRING `-17 %`、METAL `-7 %`、無音 `-85 %`。1件だけ悪化した項目があります。Duck 50% の GateDucker は約 5% 遅くなりました（`log10` が支配的なループへの高速パス判定の追加コストです）。

## v1.3.2: REAPER 互換性の修正

REAPER 互換性チェック（pluginval は全合格、VST3 検証も問題なし）で見つかった問題の修正です。新機能はなく、記載した範囲以外は音も変わりません。

- **M1 — Manual BPM が次のブロックから反映されるように修正**: Manual BPM の値が 5 ms の `SmoothedValue` を通っていましたが、FDN 系の処理ではブロックに 1 回しか進まなかったため、ノブを回してから Decay Sync / Pre-Delay Sync / Hold Sync に反映されるまで約 240 ブロック（512 サンプルで約 2.6 秒）かかっていました。スムーサーをやめ、`processBlock` でパラメータ値を直接読むようにしました（この値はブロック単位の同期値にしか使わないため、サンプル単位のスムージングは不要です）。ホスト BPM の使用時は影響ありません。
- **L1 — 同期プリディレイの上限を 500 ms から 2000 ms に引き上げ**: `120 BPM の 1/4` がちょうど 500 ms のため、`60 BPM の 1/4`（1000 ms）や `1/2`（2000 ms）は 500 ms に切り詰められ、表示上の音価と実際の遅延が一致しませんでした。上限を 2000 ms にし、60 BPM までの全音価と 30 BPM までの 1/4 音符に対応しました。代償として、プリディレイバッファが 192 kHz でチャンネルあたり約 384k サンプル（約 1.5 MB）になりますが、`prepareToPlay()` で一度だけ確保します。`20 BPM の 1/2`（6000 ms）は引き続き切り詰められます。
- **L4 — 状態復元時にホストへ通知しないように修正**: `setStateInformation` からユーザー IR を読み込むとき（およびファイル欠損時の Hall へのフォールバック）に `ir_select` を `setValueNotifyingHost` で変えていたため、オートメーション書き込みが有効な状態でプロジェクトを開くと、意図しないオートメーションが記録される可能性がありました。復元時は通知なしの `setValue` に変えました。エディタから IR を読み込むときは従来どおりホストへ通知します。
- **L5 — ノブ表示名の重複を修正**: Pre-Delay Rate のノブ表示名が Pre-Delay（ms）のノブと同じ `PRE-DLY` になっていたため、`PD-RATE` に分けました。パラメータ名はもともと別だったため、REAPER のパラメータ一覧には影響ありません。

意図的に直していないもの: **L2**（モノラル専用トラックでは読み込めない。ステレオ出力が必須の設計のため）、**L3**（CONV の IR 再構築はタイマー駆動のため、実時間より速いオフラインバウンスでは IR の切り替わりが遅れる可能性がある。IR をオーディオスレッド外で作るための代償）、**L6**（プリセット変更時に全 41 パラメータの変更通知を出す。JUCE の標準動作）。

## v1.4.0: 軽い機能追加

パラメータは 41 個（従来 34 個）。新しい 7 個のパラメータは既存の 34 個の後ろに追加したため、既存パラメータの順番と ID は変わらず、古い保存状態を読み込むと新パラメータは既定値になります。レイテンシは 0 サンプルのままです。既定値では DSP の変更はなく、既存プリセットの音は変わりません。

- **ダッキングのスレッショルド／レシオ／リリース**: ダッカーのスレッショルド（`-60 - 0 dB`、既定 `-36 dB`）、レシオ（`1 - 10`、既定 `1`）、リリース（`10 - 500 ms`、既定 `80 ms`）を調整できるようにしました。アタックは `2.0 ms` のまま固定です。レシオ `1` は従来の動作と同一です。既存のエンベロープフォロワーを使い、新しい DSP 段は追加していません。
- **出力リミッター＋出力ゲイン**: 出力段に、シーリング `-0.2 dBFS` のソフトリミッター（既定 `ON`）と出力ゲイン（`-24 - +12 dB`、既定 `0 dB`）を追加しました。リミッターが ON の場合、`Width 200 %`（残響の RMS が約 `+4 dB` 上がる場合）でも `0 dBFS` を超えません。ゲイン `0 dB` かつリミッターが働かない範囲では出力は変わりません。
- **Early / Late バランス＋ ER サイズ**: Early Reflections に、バランス（`0 - 100 %`、既定 `50 %`。`0 %` で ER は無音、`100 %` で 2 倍のレベル）とサイズ倍率（`0.5 - 2.0 倍`、既定 `1.0 倍`。4 タップ `5 / 11 / 19 / 29 ms` の遅延に倍率を掛ける）を追加しました。ER Amount `0 %` のバイパスは従来どおりです。
- **A/B スロット＋ Mix ロック**: 全状態を保存・切替する 2 つの A/B スロット（ビジュアライザヘッダの A/B ボタン）と、プリセット切替時に Mix だけを維持する Mix ロックを追加しました。A/B の復元はホストへ通知せずに行います（v1.3.2 の L4 と同じ復元規則）。プリセット変更時のホスト通知は従来どおりです。

- **共通サイドチェインによるゲート＆ダッキング**
  - ゲートとダッカーで共有するピークエンベロープフォロワー（Attack: `1.0 ms`、Release: `50.0 ms`）。
  - `-3.0 dB` のヒステリシスと `1.5 ms` の再オープン時スムージングを備えた 3 ステートゲート（`OPEN`, `HOLD`, `SHUT`）。
  - DAW の `AudioPlayHead` から取得した BPM へのテンポ同期（`1/32`, `1/16`, `1/8`, `1/4`, `1/16T`, `1/8D`、BPM 未取得時は `120.0 BPM` で動作）、またはミリ秒での直接指定。
  - スレッショルド（`-60 - 0 dB`、既定 `-36.0 dB`）、レシオ（`1 - 10`、既定 `1`）、リリース（`10 - 500 ms`、既定 `80.0 ms`）を調整できるリバーブダッキング。Attack は `2.0 ms` で固定。
- **オーディオ処理の安定性**
  - `prepareToPlay()` 時に最大 `192 kHz` 相当のディレイバッファを事前確保し、オーディオスレッド上での動的メモリ確保を行いません。
  - 連続パラメータには `5.0 ms` のスムージングを適用し、ディレイ読み出しに線形補間を使用することで、操作時のジッパーノイズを抑えています。
- **ユーザーインターフェース**
  - アスペクト比固定リサイズ対応（基準 `720 x 560 px`、最小 `540 x 420 px`、最大 `1440 x 1120 px`）。
  - 4種類のカラーテーマ（`LIGHT` / `DARK` × `ORG` / `CYN`）。選択状態はプラグインのステートと共に保存されます。
  - 160 ポイントのリアルタイム・エンベロープスコープ（`8 ms` 間隔、`1.28 s` 表示）、設定連動 Shape Guide、ステレオ幅インジケータを搭載。
  - モード専用コントロールはそのモードのときだけ表示されます（`MOD` では Mod Depth、`SHIMMER` では Shimmer Amount / Interval、`CONV` では IR 選択・ファイル読込・リバース）。

## コンボリューション（CONV モード）

- **内蔵 IR**: `Room`（0.8 s）、`Plate`（1.2 s）、`Hall`（2.0 s）。指数減衰するステレオノイズをコードで生成しているため、ファイルがなくても CONV を使えます。
- **ユーザー IR ファイル**: `LOAD IR` をクリックして WAV / AIFF / FLAC ファイルを選択します（2 秒までに切り詰め）。ファイルパスはプラグインのステートに保存され、セッション再読込時にファイルが見つからない場合は内蔵の Hall IR にフォールバックします。
- **Size** は IR の長さを切り詰めます（IR の先頭から `10 - 100 %` を使用）。**Decay** は IR に指数フェード（RT60 = Decay）を適用します。**Damping** はコンボリューション後の Wet 信号に対するローパスフィルタです。**Lo-Fi** は Wet 信号にサンプルレート低減とビット量子化を適用します。Pre-Delay、入力フィルタ、ゲート、ダッカー、Width、Mix は他のモードと同じ動作です。
- **IR Reverse** は IR を反転してから読み込みます（リバースリバーブの盛り上がり）。Decay のフェードは反転前に適用されるため、盛り上がりの音量は保たれます。
- コンボリューションのレイテンシはゼロです。IR の再構築はオーディオスレッド外（15 Hz のタイマーがパラメータ変化を監視）で行われるため、Size / Decay / IR 選択の変更で音声が途切れることはありません。

---

## 用語説明

- **FDN (Feedback Delay Network)**: 複数の遅延線（ディレイライン）の出力を行列で混合し、入力側へ帰還させて残響を作る方式です。本プラグインの `DENSE` モードで使用しています。
- **Schroeder 型リバーブ**: 並列コムフィルタと直列オールパスフィルタを組み合わせた残響生成方式です。`METAL` モードでは短いディケイ時に金属的な共振が得られます。
- **プレートリバーブ**: 短く密なディレイ長を持つ FDN 方式で、立ち上がりが速く明るい残響です（`PLATE` モード）。
- **シマーリバーブ**: 帰還経路にピッチシフターを入れたリバーブで、残響が繰り返すたびに音程が上がります（`SHIMMER` モード。長い Decay では帰還ループの安定のためシフト量に上限があります）。
- **スプリングリバーブ**: 並列コムフィルタと直列の分散性オールパスフィルタを組み合わせ、物理的なスプリングタンクの跳ねるような音色を再現する方式です（`SPRING` モード）。
- **コンボリューションリバーブ**: 録音したインパルスレスポンス（IR）と入力信号を畳み込んで残響を作る方式です。`CONV` モードでは内蔵の生成 IR 3 種か、ユーザーが読み込んだ WAV / AIFF / FLAC ファイルを使います。
- **リバーブダッキング (Reverb Ducking)**: 原音（Dry 信号）の音量に応じて残響音（Wet 信号）のゲインを一時的に下げる処理です。原音が連続するフレーズで残響による音の濁りを抑えたい場合に使用します。
- **ゲートリバーブ (Gated Reverb)**: 入力音が閾値を下回った後、設定した保持時間（Hold）だけ残響を維持し、Release 時間で遮断する処理です。

---

## パラメータ一覧

| パラメータ ID | 表示名 | 範囲 | 初期値 | 説明 |
| :--- | :--- | :--- | :--- | :--- |
| `algo` | Mode | `DENSE`, `METAL`, `PLATE`, `MOD`, `SHIMMER`, `SPRING`, `CONV` | `DENSE` | 残響アルゴリズムの切替（切替時に内部バッファをゼロクリア） |
| `size` | Size | `10.0 - 100.0 %` | `35.0 %` | 内部ディレイ長に対する空間サイズ倍率。`CONV` モードでは IR の長さを切り詰め（IR の先頭から `10 - 100 %` を使用） |
| `decay` | Decay | `0.05 - 5.00 s` | `0.80 s` | 残響の減衰時間（RT60）。`CONV` モードでは IR に指数フェード（RT60 = Decay）を適用 |
| `pdly_sync` | Pre-Delay Sync | `OFF`, `ON` | `OFF` | Pre-Delay の単位を ms と DAW テンポ同期（音価）で切替 |
| `predelay` | Pre-Delay | `0.0 - 100.0 ms` | `10.0 ms` | 入力信号がリバーブへ到達するまでの遅延時間（同期 OFF 時） |
| `pdly_rate` | Pre-Delay Rate | `1/64` .. `1/4D` | `1/32` | `Pre-Delay Sync` が `ON` のときの音価（上限 `2000 ms`、v1.3.2 から） |
| `damping` | Damping | `0.0 - 100.0 %` | `40.0 %` | 帰還ループ内の高域減衰量（`20 kHz` ～ `1 kHz`） |
| `in_hpf` | Low Cut | `20 - 1000 Hz` | `120 Hz` | 入力段 2次バターワース HPF のカットオフ周波数 |
| `in_lpf` | High Cut | `1000 - 20000 Hz` | `12000 Hz` | 入力段 2次バターワース LPF のカットオフ周波数 |
| `gate_enabled` | Gate Active | `OFF`, `ON` | `OFF` | ゲートの有効／バイパス切替 |
| `gate_thresh` | Gate Thresh | `-60.0 - 0.0 dB` | `-24.0 dB` | ゲートが開く閾値（閉じる閾値は `-3.0 dB` 下に設定） |
| `gate_sync` | Hold Sync | `OFF`, `ON` | `OFF` | ホールド時間の単位を ms と DAW テンポ同期（音価）で切替 |
| `gate_hold` | Hold Time | `0.0 - 500.0 ms` | `80.0 ms` | `Hold Sync` が `OFF` のときのゲート保持時間 |
| `gate_rate` | Hold Rate | `1/32` .. `1/8D` | `1/16` | `Hold Sync` が `ON` のときのゲート保持音価 |
| `gate_rel` | Gate Rel | `5.0 - 300.0 ms` | `30.0 ms` | ホールド終了後にゲートが閉じるまでの減衰時間 |
| `duck_amount` | Ducking | `0.0 - 100.0 %` | `0.0 %` | 原音入力時に残響を下げる深さ |
| `lofi_enabled` | Lo-Fi Feedback | `OFF`, `ON` | `OFF` | 帰還ループ内にサンプルレート低減とビット量子化を適用 |
| `width` | Width | `0.0 - 200.0 %` | `100.0 %` | 残響音の Mid/Side ステレオ幅。左右が無相関の状態で `200 %` にすると残響の RMS が約 `+4 dB` 上がるが、出力リミッター（既定 `ON`、シーリング `-0.2 dBFS`）が `0 dBFS` 以下に抑える |
| `mix` | Mix | `0.0 - 100.0 %` | `30.0 %` | 原音と残響音のバランス |
| `mod_depth` | Mod Depth | `0.0 - 100.0 %` | `0.0 %` | `MOD` モード専用。0.3 Hz のディレイ長変調の深さ（0 ～ 約8サンプル） |
| `shim_amount` | Shimmer Amount | `0.0 - 100.0 %` | `0.0 %` | `SHIMMER` モード専用。FDN へ帰還させるピッチシフト信号の量。長い Decay では帰還ループの安定のため実効ゲインに上限があり、効果は控えめになります |
| `shim_interval` | Shimmer Interval | `+12`, `+7`, `+19` | `+12` | `SHIMMER` モード専用。帰還経路のピッチシフト音程 |
| `ir_select` | Impulse Response | `Room`, `Plate`, `Hall`, `User File` | `Hall` | `CONV` モード専用。使用する IR。`User File` は `LOAD IR` で読み込んだファイルを使用し、未読込の場合は `Hall` にフォールバック |
| `ir_reverse` | IR Reverse | `OFF`, `ON` | `OFF` | `CONV` モード専用。IR を反転してから読み込む（リバースリバーブの盛り上がり） |
| `bpm_manual` | Manual BPM | `20.0 - 300.0 BPM` | `120.0 BPM` | `Use Host BPM` が OFF のとき、または DAW から BPM が取得できないときにテンポ同期で使う BPM |
| `bpm_host` | Use Host BPM | `OFF`, `ON` | `ON` | DAW の BPM が取得できるときはそれを使い、取得できないときは Manual BPM を使う |
| `decay_sync` | Decay Sync | `OFF`, `ON` | `OFF` | Decay をテンポに合わせる（`60 / BPM × 10 秒`、上限 `5.0 秒`） |
| `wet_hpf` | Wet Low Cut | `20 - 1000 Hz` | `20 Hz` | Wet 信号だけのハイパスフィルタ |
| `wet_lpf` | Wet High Cut | `1000 - 20000 Hz` | `20000 Hz` | Wet 信号だけのローパスフィルタ |
| `wet_mid` | Wet Mid 500Hz | `-24.0 - +6.0 dB` | `0.0 dB` | Wet 信号だけの `500 Hz` ピーキング EQ |
| `er_amount` | Early Refl | `0.0 - 100.0 %` | `0.0 %` | Wet 信号に混ぜる初期反射（`5 / 11 / 19 / 29 ms` のタップ） |
| `freeze` | Freeze | `OFF`, `ON` | `OFF` | コア内のテールを保持する（FDN / Schroeder 系。`CONV` では無効） |
| `duck_mode` | Duck Mode | `Single`, `2-Stage` | `Single` | `2-Stage` はダッキング中に2段目のダッキングと追加の広がりを適用 |
| `lr_delay` | L/R Delay | `0.0 - 40.0 ms` | `0.0 ms` | 右チャンネル Wet 信号の遅延（ステレオのずれ／ダブリング） |
| `duck_thresh` | Duck Thresh | `-60.0 - 0.0 dB` | `-36.0 dB` | ダッカーのスレッショルド（v1.4.0） |
| `duck_ratio` | Duck Ratio | `1.0 - 10.0` | `1.0` | ダッカーのレシオ。`1` は従来の動作と同じ（v1.4.0） |
| `duck_release` | Duck Release | `10.0 - 500.0 ms` | `80.0 ms` | ダッカーのリリース時間（v1.4.0） |
| `out_gain` | Out Gain | `-24.0 - +12.0 dB` | `0.0 dB` | Mix の後ろで掛ける出力ゲイン（v1.4.0） |
| `out_limit` | Out Limiter | `OFF`, `ON` | `ON` | シーリング `-0.2 dBFS` の出力ソフトリミッター（v1.4.0） |
| `er_balance` | ER Balance | `0.0 - 100.0 %` | `50.0 %` | Early / Late バランス。`0 %` で ER は無音、`100 %` で 2 倍のレベル（v1.4.0） |
| `er_size` | ER Size | `0.5 - 2.0 倍` | `1.0 倍` | 4 タップ（`5 / 11 / 19 / 29 ms`）の遅延に掛ける倍率（v1.4.0） |

---

## 導入方法（Windows x64 配布バイナリ）

1. GitHub Releases ページから `SD-Verb-Windows-x64.zip` をダウンロードして解凍します。
2. `SD-Verb.vst3` フォルダを `C:\Program Files\Common Files\VST3\` へコピーします。
3. REAPER を起動し、表示されない場合は **オプション -> 設定 -> プラグイン -> VST -> 再スキャン** を実行します。

---

## 初期プリセット一覧

プラグイン画面右上のドロップダウン、または REAPER 上部の VST3 プリセット一覧から選択できます。

| # | プリセット名 | モード | 用途・設定内容 |
| :---: | :--- | :---: | :--- |
| 0 | `Default (Init)` | `DENSE` | 初期設定（`Decay: 0.80 s`, `Mix: 30 %`） |
| 1 | `Main Lead - Tight Ducking` | `DENSE` | 主旋律向け。`Ducking 55 %` と `Low Cut 220 Hz` で発音中の濁りを抑える |
| 2 | `Main Lead - 1/16 Gate` | `DENSE` | 刻み・スタッカート主旋律向け。16分音符同期ゲートで拍ごとに残響を遮断 |
| 3 | `Harmony / Backing - Wide` | `DENSE` | ハモリ・バッキング向け。`Width 165 %`、`300 Hz - 8.5 kHz` 帯域制限 |
| 4 | `Vocal - Short Room + Duck` | `DENSE` | ボーカル／音声素材向け。`Pre-Delay 20 ms` で発音頭を残し `Ducking 45 %` を適用 |
| 5 | `Drum Snare - Gated Metal` | `METAL` | スネア・クラップ向け。`Hold 120 ms` / `Release 35 ms` の金属的ゲートリバーブ |
| 6 | `Drum Kit - Tight Room` | `DENSE` | ドラムバス／パーカッション向け。`Size 22 %` / `Decay 0.38 s` の短い空間 |
| 7 | `SE / Synth Hit - Metallic Tail` | `METAL` | 単発 SE・ヒット音向け。`Size 78 %` / `Decay 2.40 s` の金属的残響 |
| 8 | `Main Lead - 1/16 Sync Pre-Delay` | `DENSE` | リズミカルな主旋律向け。16分音符同期 Pre-Delay ＋ `Ducking 40 %` |
| 9 | `SE / Retro - Lo-Fi Metal` | `METAL` | レトロゲーム・低ビット風質感。`LO-FI` 帰還 ＋ `1/16T` 同期ゲート |
| 10 | `Vocal - Bright Plate` | `PLATE` | ボーカル向け。明るいプレート残響、`Pre-Delay 15 ms`、`Ducking 30 %` |
| 11 | `Pad - Modulated Hall` | `MOD` | パッド・持続音向け。`Mod Depth 60 %` の `2.80 s` ホール |
| 12 | `Pad - Shimmer +12` | `SHIMMER` | パッド・アンビエント向け。1オクターブ上のシマー（`70 %`）と `2.20 s` の残響 |
| 13 | `SE / Retro - Spring` | `SPRING` | `LO-FI` 帰還付きのレトロなスプリングタンク風 |
| 14 | `Hall - Convolution` | `CONV` | 内蔵 Hall IR（2.0 s）と `Pre-Delay 15 ms` |
| 15 | `Vocal - BPM Sync + Wet EQ` | `DENSE` | BPM 同期 Decay（`140 BPM`）と Pre-Delay（`1/16`）、Wet の `500 Hz -6 dB`、初期反射 `25 %`、2段階ダッキング、L/R Delay `20 ms` |
| 16 | `Pad - Wide Early Tail` | `DENSE` | 初期反射 `40 %` と L/R Delay `20 ms` の広いパッド残響（Freeze は演奏中にオンにして保持） |

---

## 設定例

- **発音の輪郭を保つショートリバーブ＋ダッキング（ボーカル／音MADの刻み向け）**
  - `Mode`: `DENSE`、`Size`: `35 %`、`Decay`: `0.60 s`、`Ducking`: `60 %`、`Mix`: `30 %`
  - 原音が鳴っている間は残響が下がり、音と音の隙間だけ残響が前に出ます。
## 設定例（v1.3.0）

- **BPM 同期リバーブ（ボーカル／主旋律向け）**
  - `Mode`: `DENSE`、`Decay Sync`: `ON`、`Manual BPM`: `140`（または Use Host BPM）、`Pre-Delay Sync`: `ON`、`Pre-Delay Rate`: `1/16`、`Wet Mid 500Hz`: `-6 dB`、`Early Refl`: `25 %`、`Duck Mode`: `2-Stage`
  - Decay（`140 BPM` で `4.29 秒`）と Pre-Delay が曲のテンポに合い、`500 Hz` のカットで残響がボーカルの中域を邪魔せず、2段目のダッキングで主旋律の後ろに残響が残ります。
- **フリーズしたテール（パッド／つなぎ向け）**
  - コードを鳴らしてから `Freeze`: `ON` にします。コア内のテールが `30 秒` の Decay で保持され、新しい入力は止まります。オフにするとテールが解放されます。

- **テンポ同期ゲートリバーブ（打楽器／単発ヒット向け）**
  - `Mode`: `METAL`、`Size`: `50 %`、`Decay`: `1.50 s`、`Gate Active`: `ON`、`Gate Thresh`: `-24 dB`、`Hold Sync`: `ON`、`Hold Rate`: `1/16`、`Gate Rel`: `30 ms`
  - 16分音符の長さだけ残響を残し、次の拍に合わせて残響を遮断します。

## UI 操作

- **ノブをダブルクリック**: デフォルト値にリセット
- **`Shift + ダブルクリック` / `Alt + クリック` / 数値欄クリック**: キーボードによる数値直接入力（`12k`、`1/16T` などの単位・音価表記にも対応）
- **ノブを右クリック**: DAW ホストのパラメータメニューを表示
  - 下部ストリップ（v1.3.0）: Manual BPM、Wet Low / High Cut、Wet 500 Hz、Early Refl、L/R Delay のノブと、Freeze、Decay Sync、BPM Host / Manual の切替、Duck Mode 選択。
- **右上のプリセット選択欄**: 17種類の初期プリセットを切り替え、DAW 側のプログラム表示と同期
- **モード選択欄（左列上部）**: 7種類の残響アルゴリズムを切り替えます。下のコントロールはモードに合わせて変わります。`MOD` では Mod Depth、`SHIMMER` では Shimmer Amount と Interval、`CONV` では IR 選択・`LOAD IR` ファイル読込ボタン・`REVERSE` 切替が表示されます

---

## ビルド方法（Windows x64）

### 必要環境

- Windows 10 / 11 (x64)
- CMake 3.22 以上
- Visual Studio 2022（または Build Tools for Visual Studio 2022 / C++20 対応ツールセット）
- リポジトリ直下の `JUCE/` ディレクトリに JUCE 8 を配置

### ビルド手順

```powershell
# JUCE 8 が未配置の場合はクローンする
git clone --depth 1 --branch 8.0.9 https://github.com/juce-framework/JUCE.git JUCE

# Release 構成でコンフィグ・ビルド（VST3）
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release -- /nr:false /m:1
```

> 注: MSBuild に `/nr:false /m:1` を渡すことでノード再利用を無効化し、一部の Visual Studio 2022 Build Tools 環境で発生するビルド待機（ハング）を回避できます。

### 出力ファイル

- **VST3**: `build/SDVerb_artefacts/Release/VST3/SD-Verb.vst3`

`SD-Verb.vst3` を `C:\Program Files\Common Files\VST3\` へコピーすると、REAPER などの VST3 対応 DAW から読み込めます。

---

## ディレクトリ構成

```text
.
├── .github/
│   └── workflows/
│       └── build.yml
├── .gitignore
├── CMakeLists.txt
├── LICENSE
├── README.md
├── README.ja.md
├── Resources/
│   └── Fonts/
│       ├── ChakraPetch-OFL.txt
│       ├── ChakraPetch-SemiBold.ttf
│       ├── EncodeSansExpanded-Black.ttf
│       └── OFL.txt
└── Source/
    ├── PluginEditor.cpp
    ├── PluginEditor.h
    ├── PluginProcessor.cpp
    ├── PluginProcessor.h
    ├── dsp/
    │   ├── FdnReverb.h
    │   └── GateDucker.h
    └── ui/
        ├── RetroLookAndFeel.h
        └── VerbVisualizer.h
```

## ライセンス

- プラグイン本体ソースコード: [MIT License](LICENSE)
- 組み込みフォント（`Encode Sans Expanded`, `Chakra Petch`）: [SIL Open Font License 1.1](Resources/Fonts/OFL.txt) / [ChakraPetch-OFL.txt](Resources/Fonts/ChakraPetch-OFL.txt)
- フレームワーク: [JUCE](https://juce.com/)（バイナリを再配布する場合は `JUCE/LICENSE.md` のライセンス条項を確認してください）
