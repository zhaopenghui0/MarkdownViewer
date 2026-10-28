------

### 1.3.3. 二者的核心区别

| 对比项   | Graph API       | Functional API    |
| ----- | --------------- | ----------------- |
| 编程风格  | 声明式图结构          | 命令式函数流程           |
| 核心抽象  | State、Node、Edge | entrypoint、task   |
| 状态管理  | 显式定义全局 State    | 更多依赖函数参数和返回值      |
| 流程表达  | 通过节点和边表达        | 通过普通 Python 控制流表达 |
| 可视化能力 | 强，天然适合画图和调试     | 弱，更像普通代码流程        |
| 适合场景  | 复杂工作流、多分支、多节点协作 | 简单流程、快速原型、已有代码改造  |
| 学习成本  | 相对更高            | 相对更低              |

------

### 1.3.4. 选型建议

从零构建或流程结构复杂，用 `Graph API`；现有代码改造、快速原型验证或流程逻辑简单，用 `Functional API`。

学习 `LangGraph` 建议优先掌握 `Graph API`。因为后者更能体现 `LangGraph` 的核心思想：通过 `State、Node、Edge` 显式描述一个可执行的计算图。

本文介绍 `Graph API`，对 `Functional API` 感兴趣的同学自行查阅

> https://docs.langchain.com/oss/python/langgraph/functional-api

