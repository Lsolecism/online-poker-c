-- wrk-create-room.lua
-- 用于测试创建房间API的压力测试脚本
-- 需要有效的token

-- 全局token变量
token = nil

-- 初始化
function init(args)
   local env_token = os.getenv("TEST_TOKEN")
   if env_token then
      token = env_token
   end
   -- wrk中args可能是nil或没有thread_id字段，使用时间戳和微秒作为种子
   local seed = os.time() * 1000000 + (os.clock() * 1000000) % 1000000
   math.randomseed(seed)
end

-- 生成随机房间名
function random_string(length)
   local charset = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"
   local result = ""
   for i = 1, length do
      local idx = math.random(1, #charset)
      result = result .. string.sub(charset, idx, idx)
   end
   return result
end

-- 每个请求执行前调用
function request()
   if not token then
      print("警告: 未设置token，请先设置TEST_TOKEN环境变量")
   end
   
   -- 生成随机房间名
   local room_name = "测试房间_" .. random_string(6)
   local is_private = math.random(1, 10) <= 3  -- 30%的概率是私有房间
   
   -- 构建请求体
   local body = string.format('{"name":"%s","is_private":%s}', 
                              room_name, tostring(is_private))
   
   -- 构建请求头
   local headers = {
      ["Content-Type"] = "application/json"
   }
   
   if token then
      headers["Authorization"] = "Bearer " .. token
   end
   
   -- 返回POST请求
   return wrk.format("POST", "/api/lobby/create", headers, body)
end

-- 响应处理
function response(status, headers, body)
   if status == 401 then
      print("Token过期或无效: " .. status)
   elseif status ~= 200 and status ~= 201 then
      print("创建房间失败: " .. status .. " - " .. body)
   end
end

