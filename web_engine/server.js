require('dotenv').config();
const express = require('express');
const mysql = require('mysql2/promise');
const session = require('express-session');
const bcrypt = require('bcryptjs');
const path = require('path');
const { spawn } = require('child_process');
const scriptPath = path.join(__dirname, 'python_engine', 'app.py');

const app = express();

app.use(express.json());
app.use(express.urlencoded({ extended: true }));
app.use(express.static('public'));

app.use(session({
    secret: process.env.SESSION_SECRET,
    resave: false,
    saveUninitialized: true
}));

// DATABASE CONNECTION 
const dbConfig = { host: process.env.DB_HOST || 'localhost', user: process.env.DB_USER || 'root', password: process.env.DB_PASS || '', database: process.env.DB_NAME || 'traffic_db' };

// In-memory state
let currentPhaseData = { p1: 25000, p2: 25000, buffer1: 5000, buffer2: 5000, last_updated: null, last_update_timestamp: 0, mode: "fixed" };
let systemConfig  = { last_updated: null, mode: "fixed" };

// AUTH MIDDLEWARE
function requireAuth(req, res, next) {
    if (req.session.user) next();
    else res.redirect('/index.html');
}
function requireAdmin(req, res, next) {
    if (req.session.user && req.session.user.role === 'admin') next();
    else res.status(403).send('Admin access required.');
}

// API ENDPOINTS

// Login
app.post('/api/login', async (req, res) => {
    const { username, password } = req.body;
    const connection = await mysql.createConnection(dbConfig);

    try {
    const [rows] = await connection.execute('SELECT * FROM users WHERE username=? AND status=?', [username, "activated"]);
    await connection.end();

    //if (rows.length === 0) return res.status(400).json({ error: 'User does not exist or has been deactivated!' });
    if (rows.length === 0) return res.redirect('/index.html?error=1');
    
    const user = rows[0];
    const match = await bcrypt.compare(password, user.password);
    if (!match) return res.redirect('/index.html?error=1'); /*res.status(400).json({ error: 'Invalid password' });*/

    req.session.user = { id: rows[0].id, role: rows[0].role };
    res.redirect('/stream.html');
    } catch (err) {
      //res.status(500).json({ error: 'Internal Server Error' });
      res.redirect('/index.html?error=1');
    }
    
});

// Check Auth
app.get('/api/check-auth', (req, res) => {
  if (req.session.user) {
    res.json({ loggedIn: true, username: req.session.user.username });
  } else {
    res.json({ loggedIn: false });
  }
});

// Logout
app.post('/api/logout', (req, res) => {
  // 1. Clear the default express-session cookie
  res.clearCookie('connect.sid', { path: '/' }); 

  // 2. Destroy the session on the server
  if (req.session) {
      req.session.destroy((err) => {
          if (err) {
              return res.status(500).json({ message: 'Logout failed' });
          }
          // 3. Clear all browser storage, reset server data and redirect
          currentPhaseData = { p1: 25000, p2: 25000, buffer1: 5000, buffer2: 5000, last_updated: null, last_update_timestamp: 0, mode: "fixed" };
          systemConfig  = { last_updated: null, mode: "fixed" };
          res.setHeader('Clear-Site-Data', '"cache", "cookies", "storage"');
          res.redirect('/index.html');
      });
  } else {
      res.setHeader('Clear-Site-Data', '"cache", "cookies", "storage"');
      res.redirect('/index.html');
  }
});

// Receive phase data from Python Engine and insert into database
app.post('/api/traffic', async (req, res) => {
    currentPhaseData = { ...req.body, last_updated: new Date(), last_update_timestamp : Date.now() };
    systemConfig = { ...req.body, last_updated: new Date() };
    try {
        const connection = await mysql.createConnection(dbConfig);
        await connection.execute(
            'INSERT INTO traffic_logs (mode, cars_p1, cars_p2, p1_duration, p2_duration, buffer1, buffer2) VALUES (?, ?, ?, ?, ?, ?, ?)',
            [req.body.mode, req.body.cars_p1, req.body.cars_p2, req.body.p1, req.body.p2, req.body.buffer1, req.body.buffer2]
        );
        await connection.end();
        console.error('Traffic data inserted into database.');
        res.sendStatus(200);
    } catch (err) {
        console.error('Error! Failed to inserted Traffic data into database.');
        res.sendStatus(500);
    }
});

// Provide phase data to Frontend
app.get('/api/phases', requireAuth, (req, res) => {
    res.json(currentPhaseData);
});

// Fetch Users data
app.get('/api/users-data', requireAdmin,  async (req, res) => {
    let connection;
    try {
        connection = await mysql.createConnection(dbConfig);
        const [rows] = await connection.execute(
            'SELECT id, full_name, DATE_FORMAT(dob, "%Y-%m-%d") AS dob, email, username, role, status FROM users'
        );
        await connection.end();
        res.json(rows); // Send data cleanly as JSON
    } catch (err) {
        if (connection) await connection.end();
        console.error(err);
        res.status(500).json({ error: 'Database query failed' });
    }
});

// Add new user
app.post('/api/users/add', requireAdmin, async (req, res) => {
  const { full_name, dob, email, username, password, role, status } = req.body;

  try {
    const connection = await mysql.createConnection(dbConfig);
    
    // Check if user already exists
    const [existingRows] = await connection.execute(
      'SELECT id FROM users WHERE username = ? OR email = ?', 
      [username, email]
    );

    if (existingRows.length > 0) {
      await connection.end();
      return res.status(400).send('Username or email already exists.');
    }

    // Insert new user
    const hash = await bcrypt.hash(password, 10);
    await connection.execute(
      'INSERT INTO users (full_name, dob, email, username, password, role, status) VALUES (?, ?, ?, ?, ?, ?, ?)',
      [full_name, dob, email, username, hash, role, status]
    );

    await connection.end();
    res.redirect('/users.html?success=user_created');
  } catch (error) {
    console.error('Database error:', error);
    res.status(500).send('Error creating user.');
  }
});

// Reset user password
app.post('/api/users/reset_password', requireAdmin, async (req, res) => {
  const {id, password} = req.body;

  try {
    const connection = await mysql.createConnection(dbConfig);
    
    // Check if user exists
    const [existingRows] = await connection.execute(
      'SELECT id FROM users WHERE id = ?', 
      [id]
    );

    if (existingRows.length === 0) {
      await connection.end();
      return res.status(400).send('No User with that Id exists!');
    }

    // Reset password
    const hash = await bcrypt.hash(password, 10);
    await connection.execute(
      'UPDATE users SET password = ? WHERE id = ?',
      [hash, id]
    );

    await connection.end();
    res.redirect('/users.html?success=password_reset');
  } catch (error) {
    console.error('Admin access error or Database error:', error);
    res.status(500).send('Error resetting password.');
  }
});

// Activate user
app.post('/api/users/activateUser', requireAdmin, async (req, res) => {
  const id = req.body.id;

  try {
    const connection = await mysql.createConnection(dbConfig);
    
    // Check if user exists
    const [existingRows] = await connection.execute(
      'SELECT * FROM users WHERE id = ? AND status = "deactivated"', 
      [id]
    );

    if (existingRows.length === 0) {
      await connection.end();
      return res.status(400).send('No Deactivated User with that Id exists!');
    }

    // Activate user
    await connection.execute(
      'UPDATE users SET status = "activated" WHERE id = ?',
      [id]
    );

    await connection.end();
    res.redirect('/users.html?success=user_activated');
  } catch (error) {
    console.error('Database error:', error);
    res.status(500).send('Error activating user.');
  }
});

// Deactivate User
app.post('/api/users/deactivateUser', requireAdmin, async (req, res) => {
  const id = req.body.id;

  try {
    const connection = await mysql.createConnection(dbConfig);
    
    // Check if user exists
    const [existingRows] = await connection.execute(
      'SELECT * FROM users WHERE id = ? AND status = "activated"', 
      [id]
    );

    if (existingRows.length === 0) {
      await connection.end();
      return res.status(400).send('No activated User with that Id exists!');
    }

    // Deactivate user
    await connection.execute(
      'UPDATE users SET status = "deactivated" WHERE id = ?',
      [id]
    );

    await connection.end();
    res.redirect('/users.html?success=user_deactivated');
  } catch (error) {
    console.error('Database error:', error);
    res.status(500).send('Error deactivating user.');
  }
});

// Get System Configuration and provide it to Frontend
app.get('/api/config', requireAdmin, (req, res) => {
    res.json(systemConfig);
});

// Fetch traffic data for reports
app.get('/api/traffic-data', requireAuth, async (req, res) => {
    let connection;
    try {
        connection = await mysql.createConnection(dbConfig);
        const [rows] = await connection.execute(
            'SELECT cycle_id, timestamp, mode, cars_p1, cars_p2, p1_duration, p2_duration, buffer1, buffer2 FROM traffic_logs'
        );
        await connection.end();
        res.json(rows); // Send data cleanly as JSON
    } catch (err) {
        if (connection) await connection.end();
        console.error(err);
        res.status(500).json({ error: 'Database query failed' });
    }
});

const PORT = process.env.PORT || 3000;
app.listen(PORT, () => console.log(`Web Engine running at http://localhost:${PORT}`));