---
name: vscode-iteration-mcp
description: Run and debug projects and operate integrated terminals in an open VS Code workspace through VS Code Iteration MCP. Use when the user wants launch-profile control, debugger execution controls, terminal input, retained terminal output, or commands run in background VS Code terminals.
---

# VS Code Iteration MCP

Use the connected VS Code Iteration MCP server for the user's open workspace. Discover the server's available tools and schemas before calling them; client-specific tool-name prefixes can vary. If the server is unavailable, report that and direct the user to the extension's sidebar server status and Add MCP Server to Agents action. Installing this skill does not itself connect the server.

## Launch and debug

- Use `debug_list_profiles` to find saved launch configurations and compounds. Use returned profile IDs to disambiguate equal names across folders.
- To launch what the user has selected in VS Code, call `debug_start` without `profileId`. To launch a specific saved profile, supply its returned ID.
- `debug_get_selected_profile` reports `UNSUPPORTED` in the standard extension. Do not claim that the active session, last launch, or first listed profile identifies the UI selection.
- Use `debug_get_status` to inspect the active session and observed state. Unknown state is not evidence that the target is running or paused.
- Use `debug_control` for continue, pause, stepping, restart, stop, disconnect, disconnect-and-suspend, and supported reverse-debugging actions. Controls target the currently focused debug session and thread.
- Preserve the user's distinction between stop and disconnect: disconnect is intended to detach, while stop may terminate the debug target. Do not replace an unsupported action with a different lifecycle action without user direction.
- Respect errors and adapter capabilities. Starting a project may invoke VS Code tasks or interactive prompts; distinguish a pending/accepted request from a confirmed launch or completed action.

## Terminals

- Use `terminal_list` to identify sessions by ID; names can repeat. Use `terminal_focus` to select a specific session or focus the current one.
- Use `terminal_list_profiles` to inspect configured profiles. Its `complete: false` result means auto-detected profiles may be absent; do not claim the list covers every available profile.
- Use `terminal_create` without `profileName` for the VS Code default, or supply a profile name for a specific shell. Creation focuses the new terminal.
- `terminal_send_text` sends to the active terminal. `pressEnter` defaults to `false`; set it to `true` only when execution or an Enter keypress is intended. Empty text with `pressEnter: true` sends Enter alone.
- Input and reads require an existing active terminal. If a requested session is missing or closes, report the error rather than sending input to another session.
- Use `terminal_read` to retrieve retained text, including available scrollback. Supply a positive integer `maxLines` for the last N lines; omit it when the full retained buffer is needed.
- Reads may focus the terminal, replace its selection, and temporarily use clipboard text. They cannot recover discarded scrollback or preserve every clipboard format. Treat returned output as a snapshot, not proof that a command has completed or succeeded.

## Agent terminals

The `agent_terminal_*` tools give you terminals of your own that run in the background. They never focus, show, or reveal a terminal, and they leave the user's selected terminal unchanged. Each one is named with your agent's prefix and has an icon tinted for your agent.

- Use them only when the user or project instructions tell you to run commands in VS Code terminals. Otherwise keep using your built-in shell. They are separate from the `terminal_*` tools above, which act on the user's active terminal.
- `agent_terminal_create` starts a terminal with VS Code's default shell, or with `profileName` from `terminal_list_profiles`. The profile must set a shell path. `cwd` and `name` are optional. The result includes the terminal `id` and `shellIntegration`.
- `agent_terminal_run` runs a command and waits until it finishes or `timeoutMs` passes. The default is 30000 and the maximum is 600000. The result gives `executionId`, `completed`, `exitCode` when known, and the output with terminal escape codes removed.
- For a long-running command such as a build, a watcher, or a server, run it with a short `timeoutMs`. If `completed` is `false`, the command keeps running and its output keeps being buffered. Call `agent_terminal_read` with the `executionId` later to see new output and whether it has finished. A terminal runs one command at a time: running another while one is busy returns an error.
- `agent_terminal_read` returns the buffered output for an `executionId`, or for the latest command when you omit it. It works while the command is still running. Use `maxLines` for the last N lines. Each terminal keeps its last 20 commands. When a command's output passes the buffer's size limit, the oldest lines are dropped and `truncated` is `true`.
- `agent_terminal_send_text` sends text to one agent terminal. Use it to answer a prompt, or send `"\u0003"` for Ctrl+C. `pressEnter` defaults to `false`.
- `agent_terminal_list` lists the open agent terminals in the window, with each one's agent, `busy` state, and last exit code. The user's own terminals are not listed.
- `agent_terminal_close` closes the terminal and discards its buffered output. Close terminals you no longer need.
- Output is captured only with shell integration. If `shellIntegration` is `false`, `agent_terminal_run` only types the command into the shell and returns `outputCaptured: false`. Nothing can be read back, and you cannot tell whether the command succeeded. Tell the user rather than assuming it worked.

## Connection and scope

Ports and authentication belong to extension/agent configuration, not to this skill. Do not hard-code a port or copy credentials into project instructions.

One server connection can reach every trusted VS Code window the user has open. Each tool accepts an optional `workspace` argument: the absolute path of a folder or `.code-workspace` file open in VS Code. Without it, the call goes to the default window, which the server's configuration chooses.

- When unsure which window holds the project, call `workspace_list`. It lists each window's folders and workspace file and marks the default.
- When working on a project other than the default, pass `workspace` explicitly. Do not pick an arbitrary window when the target is ambiguous; ask the user.
- Terminal IDs, agent terminal IDs, and debug sessions belong to one window. Pass the same `workspace` on every follow-up call that uses them.
- If a call reports that no window owns the default workspace, call `workspace_list` and retry with `workspace`, or ask the user to open the project in a trusted VS Code window.

The extension sidebar shows server status, port settings, agent registration, and skill installation separately. If connection settings need an update, use the extension's setup workflow for the intended scope/root. A skill or config file existing on disk does not prove that the agent has loaded it; respect native agent trust, restart requirements, and managed policy.
