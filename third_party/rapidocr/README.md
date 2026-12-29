# RapidOCR · Offline key table recognition / 离线按键表识别

FreeInput ships the Python package and three unmodified ONNX files from the [RapidOCR 1.2.3 release on PyPI](https://pypi.org/project/rapidocr-onnxruntime/1.2.3/#files). The package metadata names SWHL as author and specifies Apache-2.0.

- Wheel `rapidocr_onnxruntime-1.2.3-py3-none-any.whl`
- Wheel SHA-256 `c707d3a6eb72d13119afe9602d3cc36d8b2a4a4d74e9575cf1b0e67ed6a27819`
- [RapidOCR copyright and Apache License 2.0](LICENSE.txt) · [Original license](https://github.com/RapidAI/RapidOCR/blob/main/LICENSE)
- [Per-file SHA-256](models.sha256) relative to `Capture/Runtime/packages/rapidocr_onnxruntime/models/`

| Model / 模型 | Function / 用途 |
|---|---|
| `ch_PP-OCRv3_det_infer.onnx` | Text detection / 文本检测 |
| `ch_ppocr_mobile_v2.0_cls_infer.onnx` | Text orientation / 文字朝向分类 |
| `ch_PP-OCRv3_rec_infer.onnx` | Text recognition / 文字识别 |

[RapidOCR's model attribution](https://github.com/RapidAI/RapidOCR#models) credits [PaddleOCR](https://github.com/PaddlePaddle/PaddleOCR), Baidu and the respective model rights holders. RapidOCR describes its converted ONNX models as distributed under Apache-2.0. FreeInput takes these files from the wheel, with no conversion or retraining.

三个模型取自上方指定的官方 Python 包，已逐文件核对摘要。原始权重归百度及相应的 PaddleOCR 权利人所有，ONNX 转换由 RapidOCR 提供。依照上游说明，这些转换模型随附 Apache 2.0 许可。FreeInput 未修改模型。升级时请重新核对发布文件、来源、署名、许可和摘要。
