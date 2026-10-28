# LangGraph 总览

LangGraph 运行时底层基于自研的 Pregel 运行时，其核心思想借鉴了 Google Pregel 计算模型，用于组织和执行复杂的图计算流程。

## 1.0. `LangGraph` 和 `LangChain` 的版本迭代及定位

**LangChain 1.x** 的定位发生了明显变化：旧式 Chain、Retriever、Memory 等组件被迁移至 langchain-classic。

**LangGraph** 是更底层的编排框架与 Agent Runtime，负责复杂工作流和有状态 Agent 的执行，提供持久化、流式输出等能力。

| 对比维度 | LangChain | LangGraph |
| --- | --- | --- |
| 定位 | Agent 高层开发框架 | 底层编排框架与 Agent Runtime |
| 核心入口 | `create_agent` | `StateGraph` / `@entrypoint` |
