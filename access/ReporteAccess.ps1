#==================================================================#
#  Reporte semanal de secadoras en Access
#  Descarga el reporte de la semana desde el servidor y lo guarda
#  como un archivo .accdb con tres tablas.
#==================================================================#

param([switch]$Reintento)

# Address of the report server (AWS Lambda function URL). Replace with your own.
$url = "https://YOUR-FUNCTION-URL.lambda-url.REGION.on.aws"
$ajustes = Join-Path $env:APPDATA "ReporteSecadoras.txt"

Add-Type -AssemblyName System.Windows.Forms, System.Drawing, System.Web.Extensions
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$json = New-Object System.Web.Script.Serialization.JavaScriptSerializer
$json.MaxJsonLength = [int]::MaxValue

function Mensaje($texto, $esError) {
    $icono = if ($esError) { "Error" } else { "Information" }
    [System.Windows.Forms.MessageBox]::Show($texto, "Reporte semanal", "OK", $icono) | Out-Null
}

#---------- Motor de Access (32 o 64 bits) ----------#

function Proveedor {
    $lista = (New-Object System.Data.OleDb.OleDbEnumerator).GetElements() | ForEach-Object { $_.SOURCES_NAME }
    foreach ($p in "Microsoft.ACE.OLEDB.16.0", "Microsoft.ACE.OLEDB.12.0") {
        if ($lista -contains $p) { return $p }
    }
    return $null
}

$proveedor = Proveedor
if (-not $proveedor) {
    # El motor de Access puede estar instalado solo para la otra arquitectura
    if (-not $Reintento) {
        if ([Environment]::Is64BitProcess) { $otra = "$env:WINDIR\SysWOW64\WindowsPowerShell\v1.0\powershell.exe" }
        else { $otra = "$env:WINDIR\Sysnative\WindowsPowerShell\v1.0\powershell.exe" }
        if (Test-Path $otra) {
            Start-Process $otra -ArgumentList "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$PSCommandPath`" -Reintento"
            exit
        }
    }
    Mensaje "No se encontró el motor de Access en esta PC.`n`nInstala 'Microsoft Access Database Engine 2016 Redistributable' desde la página de Microsoft y vuelve a abrir el programa." $true
    exit 1
}

#---------- Llamadas al servidor ----------#

function Llamar([string]$metodo, [string]$ruta, $cuerpo, [string]$token) {
    $req = [System.Net.HttpWebRequest]::Create("$url/api/$ruta")
    $req.Method = $metodo
    $req.Timeout = 120000
    if ($token) { $req.Headers.Add("Authorization", "Bearer $token") }
    if ($cuerpo) {
        $bytes = [Text.Encoding]::UTF8.GetBytes($json.Serialize($cuerpo))
        $req.ContentType = "application/json"
        $s = $req.GetRequestStream()
        $s.Write($bytes, 0, $bytes.Length)
        $s.Close()
    }
    try {
        $resp = $req.GetResponse()
    }
    catch {
        $ex = $_.Exception
        while ($ex.InnerException -and -not ($ex -is [System.Net.WebException])) { $ex = $ex.InnerException }
        if (-not ($ex -is [System.Net.WebException]) -or -not $ex.Response) {
            throw "No hay conexión con el servidor. Revisa el internet de esta PC."
        }
        $texto = (New-Object IO.StreamReader($ex.Response.GetResponseStream(), [Text.Encoding]::UTF8)).ReadToEnd()
        $datos = $null
        try { $datos = $json.DeserializeObject($texto) } catch {}
        if ($datos -and $datos["error"]) { throw $datos["error"] }
        throw "El servidor respondió con un error."
    }
    $texto = (New-Object IO.StreamReader($resp.GetResponseStream(), [Text.Encoding]::UTF8)).ReadToEnd()
    $resp.Close()
    return $json.DeserializeObject($texto)
}

#---------- Crear el archivo de Access ----------#

function Crear-Access($reporte, [string]$carpeta) {
    New-Item -ItemType Directory -Force -Path $carpeta | Out-Null
    $archivo = Join-Path $carpeta ("Reporte semanal " + $reporte["desde"] + " al " + $reporte["hasta"] + ".accdb")

    # Si ya existe (por ejemplo, una semana en curso) se vuelve a crear con los datos nuevos
    if (Test-Path $archivo) {
        try { Remove-Item $archivo -ErrorAction Stop }
        catch { throw "El archivo de esa semana está abierto. Ciérralo en Access y vuelve a intentar." }
    }

    $cnx = "Provider=$proveedor;Data Source=$archivo"
    $cat = New-Object -ComObject ADOX.Catalog
    $cat.Create($cnx) | Out-Null
    $cat.ActiveConnection.Close()
    [Runtime.InteropServices.Marshal]::ReleaseComObject($cat) | Out-Null

    $con = New-Object System.Data.OleDb.OleDbConnection($cnx)
    $con.Open()
    try {
        foreach ($t in $reporte["tablas"]) {
            $cols = $t["columnas"]
            $defs = foreach ($c in $cols) {
                $tipo = switch ($c["tipo"]) { "numero" { "DOUBLE" } "entero" { "LONG" } default { "TEXT(255)" } }
                "[" + $c["nombre"] + "] " + $tipo
            }
            $cmd = $con.CreateCommand()
            $cmd.CommandText = "CREATE TABLE [" + $t["nombre"] + "] (" + ($defs -join ", ") + ")"
            [void]$cmd.ExecuteNonQuery()

            $tx = $con.BeginTransaction()
            $ins = $con.CreateCommand()
            $ins.Transaction = $tx
            $ins.CommandText = "INSERT INTO [" + $t["nombre"] + "] VALUES (" + ((1..$cols.Count | ForEach-Object { "?" }) -join ",") + ")"
            foreach ($fila in $t["filas"]) {
                $ins.Parameters.Clear()
                for ($k = 0; $k -lt $cols.Count; $k++) {
                    $v = $fila[$k]
                    $p = $ins.CreateParameter()
                    switch ($cols[$k]["tipo"]) {
                        "numero" { $p.OleDbType = [System.Data.OleDb.OleDbType]::Double }
                        "entero" { $p.OleDbType = [System.Data.OleDb.OleDbType]::Integer }
                        default  { $p.OleDbType = [System.Data.OleDb.OleDbType]::VarWChar; $p.Size = 255 }
                    }
                    if ($null -eq $v -or ($v -is [string] -and $v -eq "")) {
                        $p.Value = [DBNull]::Value
                    }
                    elseif ($cols[$k]["tipo"] -eq "numero") { $p.Value = [double]$v }
                    elseif ($cols[$k]["tipo"] -eq "entero") { $p.Value = [int]$v }
                    else { $p.Value = [string]$v }
                    [void]$ins.Parameters.Add($p)
                }
                [void]$ins.ExecuteNonQuery()
            }
            $tx.Commit()
        }
    }
    finally {
        $con.Close()
    }
    return $archivo
}

#---------- Ventana ----------#

$guardado = @{ usuario = ""; carpeta = (Join-Path ([Environment]::GetFolderPath("MyDocuments")) "Reportes de secadoras") }
if (Test-Path $ajustes) {
    $lineas = Get-Content $ajustes -Encoding UTF8
    if ($lineas.Count -ge 2) { $guardado.usuario = $lineas[0]; $guardado.carpeta = $lineas[1] }
}

$form = New-Object System.Windows.Forms.Form
$form.Text = "Reporte semanal de secadoras"
$form.ClientSize = New-Object System.Drawing.Size(440, 380)
$form.StartPosition = "CenterScreen"
$form.FormBorderStyle = "FixedDialog"
$form.MaximizeBox = $false
$form.Font = New-Object System.Drawing.Font("Segoe UI", 10)

function Etiqueta($texto, $y) {
    $l = New-Object System.Windows.Forms.Label
    $l.Text = $texto
    $l.Location = New-Object System.Drawing.Point(24, $y)
    $l.AutoSize = $true
    $form.Controls.Add($l)
}

$titulo = New-Object System.Windows.Forms.Label
$titulo.Text = "Genera el reporte de la semana en Access"
$titulo.Font = New-Object System.Drawing.Font("Segoe UI", 12, [System.Drawing.FontStyle]::Bold)
$titulo.Location = New-Object System.Drawing.Point(24, 18)
$titulo.AutoSize = $true
$form.Controls.Add($titulo)

Etiqueta "Usuario" 62
$tUsuario = New-Object System.Windows.Forms.TextBox
$tUsuario.Location = New-Object System.Drawing.Point(150, 59)
$tUsuario.Width = 266
$tUsuario.Text = $guardado.usuario
$form.Controls.Add($tUsuario)

Etiqueta "Contraseña" 102
$tClave = New-Object System.Windows.Forms.TextBox
$tClave.Location = New-Object System.Drawing.Point(150, 99)
$tClave.Width = 266
$tClave.UseSystemPasswordChar = $true
$form.Controls.Add($tClave)

Etiqueta "Semana del día" 142
$fecha = New-Object System.Windows.Forms.DateTimePicker
$fecha.Location = New-Object System.Drawing.Point(150, 139)
$fecha.Width = 266
$fecha.Format = "Long"
$fecha.MaxDate = (Get-Date).Date
$form.Controls.Add($fecha)

$nota = New-Object System.Windows.Forms.Label
$nota.Text = "Elige cualquier día de la semana que quieres. Si la semana no ha terminado, el reporte llega hasta hoy."
$nota.Location = New-Object System.Drawing.Point(150, 172)
$nota.Size = New-Object System.Drawing.Size(266, 40)
$nota.ForeColor = [System.Drawing.Color]::DimGray
$nota.Font = New-Object System.Drawing.Font("Segoe UI", 8.5)
$form.Controls.Add($nota)

Etiqueta "Guardar en" 226
$tCarpeta = New-Object System.Windows.Forms.TextBox
$tCarpeta.Location = New-Object System.Drawing.Point(150, 223)
$tCarpeta.Width = 222
$tCarpeta.Text = $guardado.carpeta
$form.Controls.Add($tCarpeta)

$bCarpeta = New-Object System.Windows.Forms.Button
$bCarpeta.Text = "..."
$bCarpeta.Location = New-Object System.Drawing.Point(378, 222)
$bCarpeta.Size = New-Object System.Drawing.Size(38, 28)
$bCarpeta.Add_Click({
    $d = New-Object System.Windows.Forms.FolderBrowserDialog
    $d.SelectedPath = $tCarpeta.Text
    if ($d.ShowDialog() -eq "OK") { $tCarpeta.Text = $d.SelectedPath }
})
$form.Controls.Add($bCarpeta)

$estado = New-Object System.Windows.Forms.Label
$estado.Location = New-Object System.Drawing.Point(24, 270)
$estado.Size = New-Object System.Drawing.Size(392, 40)
$estado.ForeColor = [System.Drawing.Color]::DimGray
$form.Controls.Add($estado)

$bGenerar = New-Object System.Windows.Forms.Button
$bGenerar.Text = "Generar reporte"
$bGenerar.Location = New-Object System.Drawing.Point(246, 320)
$bGenerar.Size = New-Object System.Drawing.Size(170, 38)
$form.Controls.Add($bGenerar)
$form.AcceptButton = $bGenerar

$bGenerar.Add_Click({
    if (-not $tUsuario.Text.Trim() -or -not $tClave.Text) {
        Mensaje "Escribe tu usuario y tu contraseña." $true
        return
    }
    $bGenerar.Enabled = $false
    $form.Cursor = [System.Windows.Forms.Cursors]::WaitCursor
    try {
        $estado.Text = "Iniciando sesión..."
        [System.Windows.Forms.Application]::DoEvents()
        $sesion = Llamar "POST" "login" @{ usuario = $tUsuario.Text.Trim(); clave = $tClave.Text } $null

        $estado.Text = "Descargando los datos de la semana..."
        [System.Windows.Forms.Application]::DoEvents()
        $reporte = Llamar "GET" ("reporte?fecha=" + $fecha.Value.ToString("yyyy-MM-dd")) $null $sesion["token"]

        $estado.Text = "Creando el archivo de Access..."
        [System.Windows.Forms.Application]::DoEvents()
        $archivo = Crear-Access $reporte $tCarpeta.Text

        Set-Content -Path $ajustes -Value @($tUsuario.Text.Trim(), $tCarpeta.Text) -Encoding UTF8
        $estado.Text = "Listo: " + (Split-Path $archivo -Leaf)
        Start-Process explorer.exe "/select,`"$archivo`""
    }
    catch {
        $estado.Text = ""
        Mensaje $_.Exception.Message $true
    }
    finally {
        $bGenerar.Enabled = $true
        $form.Cursor = [System.Windows.Forms.Cursors]::Default
    }
})

$form.Add_Shown({ if ($tUsuario.Text) { $tClave.Focus() } else { $tUsuario.Focus() } })
[void]$form.ShowDialog()
