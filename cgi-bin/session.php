<?php
// session.php — demonstrates:
// 1. Cookie set and read via HTTP_COOKIE (server passes via envp)
// 2. Query string read via QUERY_STRING / $_GET
// 3. chdir proof — writes file relative to script directory
// 4. Session persistence across requests

$cookie_header = isset($_SERVER['HTTP_COOKIE']) ? $_SERVER['HTTP_COOKIE'] : '';
$session_id    = '';

// Read existing session from cookie
if (preg_match('/session_id=([a-f0-9]+)/', $cookie_header, $m))
    $session_id = $m[1];

$is_new = empty($session_id);

// Create new session if none exists
if ($is_new) {
    $session_id = bin2hex(random_bytes(8));
    header("Set-Cookie: session_id=$session_id; Path=/; HttpOnly");
}

// Read query string: /cgi-bin/session.php?name=youssef
$name = isset($_GET['name']) ? htmlspecialchars($_GET['name']) : 'anonymous';

// Write to file — proves chdir() works (path is relative to script directory)
// Server does: chdir(script_dir) before execve — so this writes next to session.php
$log_file = 'session_log.txt';  // relative path — works because of chdir
$entry    = date('H:i:s') . " session=$session_id name=$name\n";
file_put_contents($log_file, $entry, FILE_APPEND);

// Read log to show persistence
$log = file_exists($log_file) ? file_get_contents($log_file) : 'empty';

echo "Content-Type: text/html\r\n\r\n";
?>
<!doctype html>
<html>
<head><meta charset="UTF-8"><title>Session Demo</title></head>
<body>
<h1>Session Demo</h1>

<h2>Cookie</h2>
<p>Status: <strong><?= $is_new ? 'NEW session created' : 'EXISTING session found' ?></strong></p>
<p>Session ID: <code><?= $session_id ?></code></p>
<p>Raw HTTP_COOKIE: <code><?= htmlspecialchars($cookie_header) ?: '(none)' ?></code></p>

<h2>Query String</h2>
<p>Name from ?name=: <strong><?= $name ?></strong></p>
<p>Raw QUERY_STRING: <code><?= htmlspecialchars($_SERVER['QUERY_STRING']) ?></code></p>

<h2>chdir Proof</h2>
<p>Script directory (via __DIR__): <code><?= __DIR__ ?></code></p>
<p>Log file written to: <code><?= realpath($log_file) ?: $log_file ?></code></p>

<h2>Session Log (persisted across requests)</h2>
<pre><?= htmlspecialchars($log) ?></pre>

<h2>Test Links</h2>
<a href="/cgi-bin/session.php?name=youssef">Visit as youssef</a> |
<a href="/cgi-bin/session.php?name=mehdi">Visit as mehdi</a> |
<a href="/cgi-bin/session.php?name=ayman">Visit as ayman</a>
</body>
</html>
