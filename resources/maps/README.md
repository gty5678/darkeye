# 日本都道府县边界

[japan-prefectures.geojson](japan-prefectures.geojson) 包含 47 个都道府县，每个都道府县对应一个 `MultiPolygon`。坐标顺序为经度、纬度。`properties.code` 是两位字符串形式的 JIS X 0401 都道府县代码，可作为统计关联键。`properties.name` 是日文全称。GeoJSON 的 `id` 与 `properties.code` 相同。

出典：国土交通省「国土数値情報（行政区域データ）」N03，2026 年 1 月 1 日版，经加工后使用。[原始数据](https://nlftp.mlit.go.jp/ksj/gml/datalist/KsjTmplt-N03-2026.html) · [使用条款](https://nlftp.mlit.go.jp/ksj/other/agreement_01.html) · [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)

本文件以 [Maderaojen Geodata Catalog 的都道府县数据](https://geo.maderaojen.me/en/) 为输入。该数据已从 N03 汇总到都道府县，使用的版本是 [2026-08-04.1](https://geo.maderaojen.me/datasets/jp-prefectures/releases/v1/2026-08-04.1/data.geojson)。用 Mapshaper 0.6.113 清理并简化边界，保留各都道府县，坐标精度为 0.00001 度。随后统一几何类型和多边形绕向，保留都道府县代码和日文名称。
