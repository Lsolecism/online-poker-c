-- wrk-login.lua
-- 用于测试用户登录API的压力测试脚本
-- 使用与prepare-test-users.sh注册的用户一致的格式

-- 测试用户列表（使用与prepare-test-users.sh相同的格式）
local test_users = {}

-- 尝试从test-users.txt读取用户列表
local function load_users_from_file()
   local file = io.open("test-users.txt", "r")
   if file then
      test_users = {}
      for line in file:lines() do
         if not line:match("^#") and not line:match("^%s*$") and line:match(":") then
            local email, password = line:match("([^:]+):(.+)")
            if email and password then
               table.insert(test_users, {email = email, password = password})
            end
         end
      end
      io.close(file)
   end
   
   -- 如果文件读取失败或为空，生成默认用户列表（与prepare-test-users.sh格式一致）
   if #test_users == 0 then
      for i = 1, 100 do
         table.insert(test_users, {
            email = string.format("testuser-verdwadawdaarttawdion2%d@test.com", i),
            password = "123456"
         })
      end
   end
end

-- 默认测试账户（备用）
local default_email = "testuser-verdwadawdaarttawdion21@test.com"
local default_password = "123456"

-- 初始化
function init(args)
   -- 首先尝试从文件加载用户列表
   load_users_from_file()
   
   -- wrk中args可能是nil或没有thread_id字段，使用时间戳和微秒作为种子
   local seed = os.time() * 1000000 + (os.clock() * 1000000) % 1000000
   math.randomseed(seed)
end

-- 每个请求执行前调用
function request()
   -- 从测试用户列表中随机选择一个，或使用默认账户
   local user
   if #test_users > 0 then
      user = test_users[math.random(1, #test_users)]
   else
      user = {email = default_email, password = default_password}
   end
   
   -- 构建请求体
   local body = string.format('{"email":"%s","password":"%s"}', 
                              user.email, user.password)
   
   -- 返回请求
   return wrk.format("POST", "/api/user/login", 
      {
         ["Content-Type"] = "application/json"
      },
      body)
end

-- 响应处理
function response(status, headers, body)
   if status == 200 then
      -- 登录成功，可以提取token（但wrk的Lua不支持JSON解析）
      -- 如果需要保存token用于后续测试，需要使用其他工具
   else
      print("登录失败: " .. status .. " - " .. body)
   end
end

