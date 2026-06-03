# PC端60秒录像代理

这个脚本解决的问题是：板卡不能直接操作PC硬盘，所以GPIO25按下后，板卡只发一个UDP控制命令；真正保存文件的动作由PC上的脚本完成。

## 运行顺序

1. 在PC或虚拟机上进入工程目录：

```sh
cd /mnt/hgfs/share-2/Vlc_exec
```

2. 启动PC端录像代理：

```sh
python3 pc_tools/pc_record_proxy.py
```

脚本启动后会持续生成：

```text
pc_tools/time_sync.txt
```

板卡启动脚本会读取这个文件自动设置系统时间，所以OSD上的时间来源就是PC/虚拟机当前时间。PC如果已经联网自动校时，板卡显示的时间也会跟着接近真实时间。

3. VLC打开这个地址预览：

```text
udp://@:1235
```

注意：因为脚本已经占用了板卡发来的 `1234` 端口，所以VLC这里看的是脚本转发出来的 `1235` 端口。

4. 板卡继续按原来的方式启动demo，例如：

```sh
sh /mnt/Vlc_exec/board_run_demo.sh 192.168.1.2 1234
```

5. 按下GPIO25对应按键，PC脚本会保存60秒录像：

```text
pc_tools/pc_records/pc_record_年月日_时分秒.ts
```

## 三个端口

- `1234`：板卡发视频流到PC，脚本监听这个端口。
- `1235`：脚本转发视频流给VLC，VLC打开这个端口。
- `56789`：板卡GPIO25按下后，向PC脚本发送“开始录像”命令。

## 自动校时

推荐顺序是先运行PC端脚本，再运行板卡启动脚本：

```sh
python3 pc_tools/pc_record_proxy.py
```

然后在板卡上：

```sh
sh /mnt/Vlc_exec/board_run_demo.sh 192.168.1.2 1234
```

板卡脚本会打印类似：

```text
[run_demo] sync board time from PC: 2026-06-04 10:30:00
[run_demo] board time: Thu Jun  4 10:30:00 CST 2026
```

如果没有先启动PC脚本，板卡会跳过自动校时并继续启动demo。
