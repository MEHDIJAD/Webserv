<?php
header("Content-Type: text/html");
?>
<!DOCTYPE html>
<html>
<head><meta charset="UTF-8"><title>PHP CGI</title>
<style>body{font-family:monospace;background:#0d1117;color:#c9d1d9;padding:24px;}
h1{color:#58a6ff;}table{border-collapse:collapse;width:100%;margin-top:16px;}
td,th{border:1px solid #30363d;padding:8px;text-align:left;font-size:13px;}
th{background:#161b22;color:#8b949e;}.ok{color:#3fb950;}</style>
</head>
<body>
<h1>🐘 PHP CGI — OK</h1>
<table>
  <tr><th>Variable</th><th>Value</th></tr>
  <tr><td>REQUEST_METHOD</td><td class="ok"><?= htmlspecialchars($_SERVER['REQUEST_METHOD']) ?></td></tr>
  <tr><td>QUERY_STRING</td><td><?= htmlspecialchars($_SERVER['QUERY_STRING'] ?? '') ?></td></tr>
  <tr><td>SCRIPT_FILENAME</td><td><?= htmlspecialchars($_SERVER['SCRIPT_FILENAME'] ?? '') ?></td></tr>
  <tr><td>CONTENT_TYPE</td><td><?= htmlspecialchars($_SERVER['CONTENT_TYPE'] ?? '') ?></td></tr>
  <tr><td>CONTENT_LENGTH</td><td><?= htmlspecialchars($_SERVER['CONTENT_LENGTH'] ?? '0') ?></td></tr>
  <tr><td>HTTP_HOST</td><td><?= htmlspecialchars($_SERVER['HTTP_HOST'] ?? '') ?></td></tr>
  <tr><td>HTTP_COOKIE</td><td><?= htmlspecialchars($_SERVER['HTTP_COOKIE'] ?? '') ?></td></tr>
</table>
<?php if ($_SERVER['REQUEST_METHOD'] === 'POST'): ?>
<h2 style="color:#58a6ff;margin-top:16px;">POST Body:</h2>
<pre style="background:#161b22;padding:12px;border-radius:4px;color:#3fb950;"><?= htmlspecialchars(file_get_contents('php://stdin')) ?></pre>
<?php endif; ?>
<?php if (!empty($_SERVER['QUERY_STRING'])): ?>
<h2 style="color:#58a6ff;margin-top:16px;">Query Parameters:</h2>
<pre style="background:#161b22;padding:12px;border-radius:4px;color:#d29922;"><?= htmlspecialchars(print_r($_GET, true)) ?></pre>
<?php endif; ?>
</body>
</html>
