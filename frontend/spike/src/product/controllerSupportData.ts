export type ControllerSupportEntry={id:string;model:string;transport:string;features:string;status:'verified'|'unverified';notes:string};
// Public, non-personal evidence inventory. Do not promote fixture tests to real-device passes.
export const controllerSupport:ControllerSupportEntry[]=[
 {id:'ds4',model:'DualShock 4',transport:'USB / 蓝牙',features:'按键、摇杆、扳机、触摸板、六轴',status:'verified',notes:''},
 {id:'ds5',model:'DualSense',transport:'USB / 蓝牙',features:'按键、摇杆、扳机、触摸板、六轴',status:'unverified',notes:''},
 {id:'dse',model:'DualSense Edge',transport:'USB / 蓝牙',features:'按键、额外键、摇杆、扳机、触摸板、六轴',status:'verified',notes:''},
 {id:'switch-pro',model:'Switch Pro',transport:'USB / 蓝牙',features:'按键、摇杆、六轴、校准数据',status:'unverified',notes:''},
 {id:'joy-left',model:'Joy-Con (L)',transport:'蓝牙',features:'按键、摇杆、六轴',status:'unverified',notes:''},
 {id:'joy-right',model:'Joy-Con (R)',transport:'蓝牙',features:'按键、摇杆、六轴',status:'unverified',notes:''},
 {id:'joy-pair',model:'Joy-Con Pair',transport:'左右蓝牙组合',features:'组合按键、双摇杆、运动来源选择',status:'verified',notes:''},
 {id:'joy-grip',model:'Joy-Con Charging Grip',transport:'USB',features:'左右输入、摇杆、六轴',status:'unverified',notes:'需要支持 USB 数据传输的充电握把。'},
 {id:'switch2-pro',model:'Switch 2 Pro',transport:'USB',features:'按键、背键、摇杆、六轴、校准数据',status:'unverified',notes:'暂不支持蓝牙连接。'},
 {id:'joy2-left',model:'Joy-Con 2 (L)',transport:'USB',features:'按键、摇杆、六轴、校准数据',status:'unverified',notes:'暂不支持蓝牙连接。'},
 {id:'joy2-right',model:'Joy-Con 2 (R)',transport:'USB',features:'按键、摇杆、六轴、校准数据',status:'unverified',notes:'暂不支持蓝牙连接。'},
 {id:'xbox-native',model:'Xbox / Windows Input',transport:'Windows 原生输入',features:'按键、摇杆、模拟扳机',status:'verified',notes:''},
 {id:'x360',model:'Xbox 360',transport:'USB / 无线接收器',features:'按键、摇杆、模拟扳机',status:'unverified',notes:''},
 {id:'xgip',model:'Xbox One / Series (GIP)',transport:'USB',features:'按键、摇杆、扳机、协议声明的额外键',status:'unverified',notes:''},
 {id:'xbt',model:'Xbox One / Series',transport:'蓝牙 HID',features:'按键、摇杆、模拟扳机',status:'unverified',notes:''},
 {id:'luna',model:'Amazon Luna',transport:'已识别的 HID 接口',features:'按键、摇杆、扳机',status:'unverified',notes:''},
 {id:'stadia',model:'Google Stadia',transport:'已识别的 HID 接口',features:'按键、摇杆、扳机',status:'unverified',notes:''},
 {id:'g7',model:'GameSir G7 Pro 8K',transport:'USB / 接收器增强接口',features:'普通输入、L4/R4/L5/R5、六轴',status:'unverified',notes:'请使用增强输入模式；Xbox 兼容模式可能不提供额外键和陀螺仪。'},
 {id:'tarantula',model:'GameSir Tarantula 8K / 九尾狐 8K',transport:'USB / 接收器增强接口',features:'普通输入、独立额外键、六轴',status:'unverified',notes:'请使用增强输入模式；Xbox 兼容模式可能不提供额外键和陀螺仪。'},
 ...['Vader 2','Vader 2 Pro','Vader 3','Apex 3'].map(model=>({id:'fly-'+model,model:'Flydigi '+model,transport:'USB / 接收器老协议',features:'普通输入、型号声明的额外键',status:'unverified' as const,notes:'若用接收器连接，请查看下方“飞智老接收器 / 未知型号”。'})),
 {id:'apex2',model:'Flydigi Apex 2 / 八爪鱼 2',transport:'老协议 / 接收器',features:'普通输入、额外键、独立轴、ABXY 滚轮（型号确认时）',status:'verified',notes:'若用接收器连接，请查看下方“飞智老接收器 / 未知型号”。'},
 ...['Vader 3 Pro','Vader 4 Pro','Apex 4'].map(model=>({id:'fly-'+model,model:'Flydigi '+model,transport:'USB / 接收器老协议',features:'普通输入、独立额外键、六轴',status:'unverified' as const,notes:'若用接收器连接，请查看下方“飞智老接收器 / 未知型号”。'})),
 ...['Vader 5 Pro','Apex 5','Apex 6'].map(model=>({id:'fly-'+model,model:'Flydigi '+model,transport:'USB / 接收器新协议',features:'普通输入、独立额外键、六轴',status:'unverified' as const,notes:'请在手柄设置中允许第三方软件接入。'})),
 {id:'fly-unknown',model:'飞智老接收器 / 未知型号',transport:'老款 USB 接收器',features:'编号按键、6 个轴、十字键',status:'verified',notes:'请切换安卓 / 原生模式。编号控件可在“调整布局”中组合和重命名；未知型号不提供标准陀螺仪。'},
 {id:'generic',model:'标准自描述 HID',transport:'系统可读取的 HID 输入集合',features:'描述符声明的按键、轴、方向帽及已支持的传感器字段',status:'verified',notes:''}
];
