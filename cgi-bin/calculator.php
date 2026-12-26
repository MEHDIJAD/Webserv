<?php
header("Content-Type: text/html");

// Use $_REQUEST to handle both GET and POST
$a = isset($_REQUEST['a']) ? (float)$_REQUEST['a'] : 0;
$b = isset($_REQUEST['b']) ? (float)$_REQUEST['b'] : 0;
$op = isset($_REQUEST['op']) ? $_REQUEST['op'] : 'add';

$result = 0;
$error = "";

switch ($op) {
    case 'add': $result = $a + $b; break;
    case 'sub': $result = $a - $b; break;
    case 'mul': $result = $a * $b; break;
    case 'div': 
        if ($b != 0) $result = $a / $b;
        else $error = "Division by zero!";
        break;
    default: $error = "Unknown operator";
}

?>
<!DOCTYPE html>
<html>
<head><title>PHP Calculator</title></head>
<body style="font-family: sans-serif; padding: 20px;">
    <h1>CGI Calculator</h1>
    <p>Method: <b><?php echo $_SERVER['REQUEST_METHOD']; ?></b></p>
    <?php if ($error): ?>
        <p style="color: red;">Error: <?php echo $error; ?></p>
    <?php else: ?>
        <p><?php echo "$a " . htmlspecialchars($op) . " $b = "; ?><b><?php echo $result; ?></b></p>
    <?php endif; ?>
</body>
</html>
