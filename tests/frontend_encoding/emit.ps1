[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
@{name='新配置 · 仅键鼠';id='test'}|ConvertTo-Json -Compress
