-- wrk-register.lua
-- 用于测试用户注册API的压力测试脚本
-- 按顺序生成用户，密码固定为123456
-- 注意：此脚本会生成新用户，可能与prepare-test-users.sh注册的用户冲突

-- 使用wrk的request()函数被调用的次数作为用户编号
-- 每个线程独立计数，使用线程的唯一标识来区分

-- 全局变量（每个线程独立）
counter = 0
base_id = 0
START_ID = 10000  -- 起始ID，避免与prepare-test-users.sh注册的用户冲突

-- 初始化（每个线程执行一次）
function init(args)
   -- 使用当前时间的毫秒部分和随机数作为线程的起始ID
   -- 这样可以确保不同线程有不同的起始值
   local time_ms = math.floor(os.clock() * 1000) % 10000
   local rand = math.random(1000, 9999)
   base_id = time_ms * 10000 + rand
   counter = 0
   
   -- 初始化随机种子
   math.randomseed(os.time() + base_id)
end

-- 每个请求执行前调用
function request()
   -- 递增计数器
   counter = counter + 1
   
   -- 生成唯一且有序的用户编号
   -- 格式: {START_ID + base_id * 100000 + counter} 确保跨线程的唯一性
   -- 使用与prepare-test-users.sh不同的起始ID，避免冲突
   local user_num = START_ID + base_id * 100000 + counter
   local username = string.format("testuser-verdwadawdaarttawdion2%d", user_num)
   local email = string.format("testuser-verdwadawdaarttawdion2%d@test.com", user_num)
   local password = "123456"  -- 固定密码
   
   -- 构建请求体
   local body = string.format('{"name":"%s","email":"%s","password":"%s"}', 
                              username, email, password)
   
   -- 返回请求
   return wrk.format("POST", "/api/user/register", 
      {
         ["Content-Type"] = "application/json"
      },
      body)
end

-- 响应处理
function response(status, headers, body)
   if status ~= 200 and status ~= 201 then
      -- 只打印错误，不打印成功（避免输出过多）
      if status == 409 then
         -- 409表示用户已存在，这是正常的，不打印
      else
         print("注册失败: " .. status .. " - " .. string.sub(body, 1, 100))
      end
   end
end
