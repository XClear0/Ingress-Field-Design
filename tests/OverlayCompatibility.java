package io.github.xclear0.maxfieldoverlay;

import java.io.FileInputStream;
import java.io.OutputStreamWriter;
import java.nio.charset.StandardCharsets;
import java.util.List;
import org.json.JSONArray;
import org.json.JSONObject;

// Compile beside the application's unmodified parser/model/key counter.
public final class OverlayCompatibility {
    public static void main(String[] paths) throws Exception {
        JSONArray files = new JSONArray();
        for (String path : paths) {
            List<LinkStep> steps;
            try (FileInputStream stream = new FileInputStream(path)) {
                steps = PlanParser.parse(stream);
            }
            PlanKeys keys = PlanKeys.forPlan(steps);
            JSONArray parsed = new JSONArray();
            JSONArray remaining = new JSONArray();
            for (int i = 0; i < steps.size(); ++i) {
                parsed.put(steps.get(i).toJson());
                remaining.put(keys.remainingForOriginAfter(i));
            }
            JSONObject file = new JSONObject();
            file.put("path", path);
            file.put("steps", parsed);
            file.put("remainingKeys", remaining);
            file.put("totalKeys", PlanKeys.totalForPlan(steps));
            files.put(file);
        }
        OutputStreamWriter output = new OutputStreamWriter(System.out, StandardCharsets.UTF_8);
        output.write(files.toString());
        output.flush();
    }
}
