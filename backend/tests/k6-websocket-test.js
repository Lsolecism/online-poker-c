// k6-websocket-test.js
// 用于测试WebSocket连接的压力测试脚本
import ws from 'k6/ws';
import { check, sleep } from 'k6';
import http from 'k6/http';

// 服务器配置
const SERVER_URL = __ENV.SERVER_URL || 'http://localhost:8080';
const WS_URL = __ENV.WS_URL || 'ws://localhost:8080';

// 测试配置 - 可以修改这些参数来调整压力
export let options = {
  stages: [
    // 阶段1: 在30秒内逐渐增加到50个并发连接
    { duration: '30s', target: 50 },
    // 阶段2: 保持50个连接1分钟
    { duration: '1m', target: 50 },
    // 阶段3: 在30秒内逐渐增加到100个并发连接
    { duration: '30s', target: 100 },
    // 阶段4: 保持100个连接1分钟
    { duration: '1m', target: 100 },
    // 阶段5: 在30秒内逐渐增加到200个并发连接
    { duration: '30s', target: 200 },
    // 阶段6: 保持200个连接1分钟
    { duration: '1m', target: 200 },
    // 阶段7: 逐渐减少到0
    { duration: '30s', target: 0 },
  ],
  thresholds: {
    // 设置性能阈值
    'http_req_duration': ['p(95)<500'],  // 95%的HTTP请求应在500ms内完成
    'ws_connecting': ['rate<0.1'],       // 连接失败率应小于10%
  },
};

// 每个虚拟用户执行的测试
export default function () {
  // 步骤1: 登录获取token
  let loginEmail = `testuser${__VU}@test.com`;
  let loginPassword = 'test123';
  
  // 如果用户不存在，先尝试注册（可选）
  // 实际测试中建议预先创建测试用户
  
  let loginRes = http.post(`${SERVER_URL}/api/user/login`, 
    JSON.stringify({
      email: loginEmail,
      password: loginPassword
    }),
    { 
      headers: { 
        'Content-Type': 'application/json' 
      } 
    }
  );

  // 如果登录失败，尝试使用默认测试账户
  let token = null;
  if (loginRes.status === 200) {
    let loginData = JSON.parse(loginRes.body);
    token = loginData.token;
  } else {
    // 尝试使用默认测试账户
    let defaultLoginRes = http.post(`${SERVER_URL}/api/user/login`, 
      JSON.stringify({
        email: 'test@example.com',
        password: 'test123'
      }),
      { 
        headers: { 
          'Content-Type': 'application/json' 
        } 
      }
    );
    
    if (defaultLoginRes.status === 200) {
      let defaultLoginData = JSON.parse(defaultLoginRes.body);
      token = defaultLoginData.token;
    }
  }

  if (!token) {
    console.log(`虚拟用户 ${__VU}: 登录失败，跳过WebSocket测试`);
    return;
  }

  // 步骤2: 创建测试房间或加入房间
  let roomId = null;
  
  // 尝试创建测试房间
  let createRoomRes = http.post(`${SERVER_URL}/api/lobby/create_test`,
    JSON.stringify({}),
    { 
      headers: { 
        'Content-Type': 'application/json',
        'Authorization': `Bearer ${token}`
      } 
    }
  );

  if (createRoomRes.status === 200) {
    let roomData = JSON.parse(createRoomRes.body);
    roomId = roomData.room_id;
  } else {
    // 如果创建失败，尝试获取房间列表并加入第一个房间
    let roomsRes = http.post(`${SERVER_URL}/api/lobby/rooms`,
      JSON.stringify({ page: 1 }),
      { 
        headers: { 
          'Content-Type': 'application/json',
          'Authorization': `Bearer ${token}`
        } 
      }
    );
    
    if (roomsRes.status === 200) {
      let roomsData = JSON.parse(roomsRes.body);
      if (roomsData.rooms && roomsData.rooms.length > 0) {
        roomId = roomsData.rooms[0].room_id;
        
        // 尝试加入房间
        let joinRes = http.post(`${SERVER_URL}/api/room/join`,
          JSON.stringify({ room_id: roomId }),
          { 
            headers: { 
              'Content-Type': 'application/json',
              'Authorization': `Bearer ${token}`
            } 
          }
        );
        
        if (joinRes.status !== 200) {
          console.log(`虚拟用户 ${__VU}: 加入房间失败，跳过WebSocket测试`);
          return;
        }
      }
    }
  }

  if (!roomId) {
    console.log(`虚拟用户 ${__VU}: 无法获取房间ID，跳过WebSocket测试`);
    return;
  }

  // 步骤3: 建立WebSocket连接
  let url = `${WS_URL}/ws?room_id=${roomId}&token=${token}`;
  
  let response = ws.connect(url, {}, function (socket) {
    // 连接打开时的回调
    socket.on('open', function () {
      console.log(`虚拟用户 ${__VU}: WebSocket连接已建立，房间ID: ${roomId}`);
      
      // 发送心跳消息
      socket.send(JSON.stringify({
        type: 'ping'
      }));
    });

    // 收到消息时的回调
    socket.on('message', function (data) {
      try {
        let message = JSON.parse(data);
        
        // 验证收到消息
        check(message, {
          '收到消息': (msg) => msg !== null,
          '消息有type字段': (msg) => msg.type !== undefined,
        });
        
        // 根据消息类型响应
        if (message.type === 'game_state') {
          // 模拟游戏操作：随机选择动作
          let actions = ['call', 'fold', 'check', 'raise'];
          let randomAction = actions[Math.floor(Math.random() * actions.length)];
          
          socket.send(JSON.stringify({
            type: 'game_action',
            action: randomAction
          }));
          
          sleep(0.5); // 等待0.5秒后再发送下一个操作
        } else if (message.type === 'game_hand') {
          // 收到手牌
          console.log(`虚拟用户 ${__VU}: 收到手牌`);
        } else if (message.type === 'pong') {
          // 收到心跳响应
          // 可以定期发送ping保持连接
        }
      } catch (e) {
        console.log(`虚拟用户 ${__VU}: 解析消息失败: ${e}`);
      }
    });

    // 连接关闭时的回调
    socket.on('close', function () {
      console.log(`虚拟用户 ${__VU}: WebSocket连接已关闭`);
    });

    // 错误回调
    socket.on('error', function (e) {
      console.log(`虚拟用户 ${__VU}: WebSocket错误: ${e}`);
    });
    
    // 保持连接一段时间（模拟实际游戏场景）
    sleep(10); // 保持连接10秒
    
    // 发送关闭消息
    socket.close();
  });

  // 验证连接是否成功建立
  check(response, {
    'WebSocket连接成功': (r) => r && r.status === 101,
  });
}


