# 开源项目参考

以下是开发过程中参考的开源项目和对应提交。AirLens 使用自己的实现，安装包不携带这些仓库、应用或二进制文件。

| 项目 | 查看位置 | 对 AirLens 的影响 |
|---|---|---|
| [CamDroid](https://github.com/Shishir-ip/CamDroid/tree/bbb9c09) · MIT | `android/app/src/main/java/com/shishir/camdroid/engine/` 的 Discovery、CameraService、H264Encoder | 只在 Wi-Fi 地址变化时重新绑定。由用户显式启动带停止按钮的相机前台服务。只有传输时持有 CPU 和高性能 Wi-Fi 锁。编码器申请实时优先级与零额外延迟。 |
| [MyCam](https://github.com/whoissaaif/mycam/tree/01b812b) · MIT | `pc/companion/discovery.h`，手机端 WebcamService 和 CameraStreamer | 电脑主动发送带版本和随机查询值的请求。按回包源地址建立连接。使用采集时间戳区分采集、排队和网络延迟。主后摄 Camera ID 0 未报告 1080p 高速模式，保留 30 fps。 |
| [scrcpy](https://github.com/Genymobile/scrcpy/tree/04ef9f6) · Apache-2.0 | `app/src/frame_buffer.c`、服务端 Streamer | 消费者停顿后优先交付较新的画面。Windows 继续解码参考帧，省略过期帧从显卡回读和向应用交付的步骤。 |
| [DroidLens](https://github.com/Sfix0/DroidLens/tree/46fde1e) · MIT | `client/Network/VideoDecoder.cs`、手机端 NsdHelper 和 VideoEncoder | 发送队列限制为两帧，积压超过 50 ms 或队列已满时清掉积压，等关键帧再继续。预览提交队列单独限流。 |

## 开发记录（早期版本）

- 发现协议用局域网广播和组播。Windows 通过 IPv4 私网网卡发送临时查询，手机只回应指定电脑。无法发现时尝试保存的地址，已记录设备标识时还需通过 HTTP 对照标识。不会逐个扫描 IP。未实现通用 mDNS 浏览。
- Windows 在一次读取中最多追赶 12 帧。应用正常消费时不额外增加等待。手机发送队列中的帧尚未进入 TCP，清理队列不能撤回已交给操作系统的字节。
- 单路 1080p30 的编码器可在手机预览销毁时继续工作。极速模式在后台每十帧抽样一次亮度，用于短曝光调节，均衡及画质优先使用系统自动曝光。手机停止传输且在后台时释放相机。前台服务不自动开机启动。
- UDP 发现、设备标识和 IP 限制都不能代替网络加密。仅在可信局域网使用。
