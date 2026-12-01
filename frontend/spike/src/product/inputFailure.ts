// Human-readable summary alongside the unchanged native diagnostic code.
export function inputFailure(detail:string|undefined){
 if(!detail)return '';
 if(/SWITCH2_USB_COMPANION_UNAVAILABLE|INPUT_TRANSPORT_CAPABILITY_MISSING.*switch2/i.test(detail))return '已发现 Switch 2 的 HID 接口，但缺少同一设备的 USB 初始化接口。发现设备不等于初始化成功；请导出诊断核对连接与接口，程序没有更改驱动。';
 if(/SWITCH2_CALIBRATION_/.test(detail))return '未能完整读取 Switch 2 出厂校准数据，本次输入初始化已停止，未使用无效校准继续映射。';
 if(/SWITCH2_SETUP_|SWITCH2_USB_INTERFACE_BUSY|SWITCH2_USB_ENDPOINTS_INVALID/.test(detail))return 'Switch 2 的 USB 初始化交互未完成。请关闭占用此设备的其他软件后重新连接输入，并保留诊断记录。';
 if(/INPUT_OPEN_FAILED|INPUT_READER_START_FAILED/.test(detail))return '无法打开或读取输入端点，可能已断开、被占用或没有访问权限。请检查连接后重新连接输入。';
 if(/DISCONNECTED_DURING_INITIALIZE/.test(detail))return '初始化期间连接中断。请确认手柄已开机并重新连接输入。';
 if(/INITIALIZE|TRANSPORT_CAPABILITY|PROTOCOL_/.test(detail))return '设备初始化未完成。请查看下方原始原因；自动重试有次数限制，可在检查后手动重新连接输入。';
 return '';
}
